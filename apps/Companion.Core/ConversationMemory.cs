using Microsoft.Data.Sqlite;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace Companion;

// The archive is append-only until Clear. Only a small page of text needs to be
// decrypted to display chat or prepare a request. Never index plaintext in SQLite.
internal sealed class ConversationMemory(string path)
{
    internal const int PageSize=60;
    private const string Pinned="\0remember", Topic="\0topic";
    internal string Database=>path+".sqlite3";
    private static readonly HashSet<string> Common=new(StringComparer.Ordinal) {
        "what","the","and","for","that","was","are","you","remember","have","with","about","this","any","did","your","how",
        "это","что","как","тебя","про","помнишь","меня","для","мне","или"
    };
    private static readonly Regex Keywords=new(@"[\p{L}\p{N}]+");
    private static readonly Regex Facts=new(@"\b(remember|favorite|favourite|my name|запомни|любимый|меня зовут)\b",RegexOptions.IgnoreCase);
    private static HashSet<string> Terms(string s)=>Keywords.Matches(s.ToLowerInvariant()).Select(m=>m.Value).ToHashSet(StringComparer.Ordinal);
    private static bool Useful(string word)=>word.Length>=3 && !Common.Contains(word);

    // An independent, DPAPI-protected key per avatar prevents the database
    // from containing readable search terms. Equal words have equal tags.
    private static byte[] Tag(byte[] key,string term)=>HMACSHA256.HashData(key,Encoding.UTF8.GetBytes(term))[..16];
    private static byte[] Protect(byte[] value)=>ProtectedData.Protect(value,null,DataProtectionScope.CurrentUser);
    private static byte[] Unprotect(byte[] value)=>ProtectedData.Unprotect(value,null,DataProtectionScope.CurrentUser);
    private static T Decode<T>(byte[] encrypted)
    {
        byte[] plain=Unprotect(encrypted);
        try { return JsonSerializer.Deserialize<T>(plain)??throw new InvalidDataException(); }
        finally { CryptographicOperations.ZeroMemory(plain); }
    }
    private static byte[] Encode(Turn turn)
    {
        if(turn.role is not ("user" or "assistant") || turn.content is not {Length:>0 and <=1800}) throw new InvalidDataException();
        var plain=JsonSerializer.SerializeToUtf8Bytes(turn);
        try { return Protect(plain); }
        finally { CryptographicOperations.ZeroMemory(plain); }
    }
    private bool initialized;
    private SqliteConnection Open()
    {
        Directory.CreateDirectory(Path.GetDirectoryName(Database)!);
        var db=new SqliteConnection(new SqliteConnectionStringBuilder{DataSource=Database,Pooling=false,DefaultTimeout=3}.ToString());
        try {
            db.Open();
            if(!initialized) Initialize(db);
            return db;
        } catch { db.Dispose(); throw; }
    }
    private void Initialize(SqliteConnection db)
    {
        using var tx=db.BeginTransaction();
        using var cmd=db.CreateCommand();
        cmd.Transaction=tx;
        cmd.CommandText="""
            CREATE TABLE IF NOT EXISTS metadata(id INTEGER PRIMARY KEY, secret BLOB NOT NULL);
            CREATE TABLE IF NOT EXISTS messages(id INTEGER PRIMARY KEY, body BLOB NOT NULL);
            CREATE TABLE IF NOT EXISTS terms(tag BLOB NOT NULL, id INTEGER NOT NULL, PRIMARY KEY(tag,id)) WITHOUT ROWID;
            SELECT secret FROM metadata WHERE id=1;
            """;
        var existing=cmd.ExecuteScalar() as byte[];
        if(existing==null) {
            var key=RandomNumberGenerator.GetBytes(32);
            try {
                cmd.CommandText="INSERT INTO metadata VALUES (1,$key)";
                cmd.Parameters.AddWithValue("$key",Protect(key));
                cmd.ExecuteNonQuery();
                // Import the old DPAPI blob in the same transaction as the marker.
                // A crash after commit cannot cause duplicate imports.
                if(File.Exists(path)) {
                    var legacy=Decode<List<Turn>>(File.ReadAllBytes(path));
                    Write(db,tx,key,legacy);
                }
            } finally { CryptographicOperations.ZeroMemory(key); }
        } else {
            CryptographicOperations.ZeroMemory(Unprotect(existing));
        }
        tx.Commit();
        initialized=true;
        // The old encrypted file remains intact if initialization or migration failed.
        if(File.Exists(path)) File.Delete(path);
    }
    private static byte[] Key(SqliteConnection db,SqliteTransaction? tx=null)
    {
        using var cmd=db.CreateCommand();
        cmd.Transaction=tx;
        cmd.CommandText="SELECT secret FROM metadata WHERE id=1";
        return Unprotect((byte[])cmd.ExecuteScalar()!);
    }
    private static void Write(SqliteConnection db,SqliteTransaction tx,byte[] key,IEnumerable<Turn> batch)
    {
        using var insert=db.CreateCommand();
        insert.Transaction=tx;
        insert.CommandText="INSERT INTO messages(body) VALUES($body) RETURNING id";
        var body=insert.Parameters.Add("$body",SqliteType.Blob);
        using var index=db.CreateCommand();
        index.Transaction=tx;
        index.CommandText="INSERT INTO terms(tag,id) VALUES($tag,$id)";
        var tag=index.Parameters.Add("$tag",SqliteType.Blob);
        var id=index.Parameters.Add("$id",SqliteType.Integer);
        foreach(var turn in batch) {
            if(turn.Visual) continue;
            body.Value=Encode(turn);
            id.Value=(long)insert.ExecuteScalar()!;
            var words=Terms(turn.content);
            foreach(var word in words) {
                tag.Value=Tag(key,word);
                index.ExecuteNonQuery();
            }
            if(turn.role=="user") {
                foreach(var word in words.Where(Useful)) {
                    tag.Value=Tag(key,"u:"+word);
                    index.ExecuteNonQuery();
                }
                if(Facts.IsMatch(turn.content)) { tag.Value=Tag(key,Pinned); index.ExecuteNonQuery(); }
                if(words.Count(Useful)>=2) { tag.Value=Tag(key,Topic); index.ExecuteNonQuery(); }
            }
        }
    }
    internal void Append(params Turn[] batch)
    {
        using var db=Open();
        using var tx=db.BeginTransaction();
        var key=Key(db,tx);
        try { Write(db,tx,key,batch); tx.Commit(); }
        finally { CryptographicOperations.ZeroMemory(key); }
    }
    private static List<Turn> Collect(SqliteCommand cmd)
    {
        var list=new List<Turn>();
        using var rows=cmd.ExecuteReader();
        while(rows.Read()) list.Add(Decode<Turn>((byte[])rows[0]));
        list.Reverse();
        return list;
    }
    private static string Bind(SqliteCommand cmd,byte[] key,IEnumerable<string> words)
    {
        var names=new List<string>();
        foreach(var word in words) {
            var name="$w"+names.Count;
            cmd.Parameters.AddWithValue(name,Tag(key,word));
            names.Add(name);
        }
        return string.Join(",",names);
    }
    internal List<Turn> Read(int page=0,string search="")
    {
        if(page<0) throw new ArgumentOutOfRangeException(nameof(page));
        if(!File.Exists(path) && !File.Exists(Database)) return [];
        using var db=Open();
        using var cmd=db.CreateCommand();
        string filter="";
        var words=Terms(search).Take(24).ToArray();
        if(words.Length>0) {
            var key=Key(db);
            try {
                string tags=Bind(cmd,key,words);
                filter=$" WHERE id IN (SELECT id FROM terms WHERE tag IN ({tags}) GROUP BY id HAVING count(*)=$count)";
                cmd.Parameters.AddWithValue("$count",words.Length);
            } finally { CryptographicOperations.ZeroMemory(key); }
        }
        cmd.CommandText="SELECT body FROM messages"+filter+" ORDER BY id DESC LIMIT $page OFFSET $skip";
        cmd.Parameters.AddWithValue("$page",PageSize);
        cmd.Parameters.AddWithValue("$skip",(long)page*PageSize);
        return Collect(cmd);
    }

    // Retrieve matching and explicitly marked memories across the entire archive.
    // The in-memory tail covers recent turns, including any session-only replies.
    internal List<Turn> Recall(string query,bool spontaneous)
    {
        if(!File.Exists(Database)) return [];
        using var db=Open();
        var key=Key(db);
        try {
            var words=Terms(query).Where(Useful).Take(64).Select(w=>"u:"+w).ToList();
            words.Add(Pinned);
            if(spontaneous) words.Add(Topic);
            using var cmd=db.CreateCommand();
            string tags=Bind(cmd,key,words);
            cmd.CommandText=$"""
                WITH hits AS (
                    SELECT id, sum(CASE tag WHEN $pin THEN 2 WHEN $topic THEN 1 ELSE 5 END) score
                    FROM terms WHERE tag IN ({tags}) AND id <= (SELECT max(id)-12 FROM messages)
                    GROUP BY id ORDER BY score DESC,id DESC LIMIT 16
                )
                SELECT body FROM messages JOIN hits USING(id) ORDER BY id DESC
                """;
            cmd.Parameters.AddWithValue("$pin",Tag(key,Pinned));
            cmd.Parameters.AddWithValue("$topic",Tag(key,Topic));
            return Collect(cmd);
        } finally { CryptographicOperations.ZeroMemory(key); }
    }
    internal static IEnumerable<Turn> Context(IEnumerable<Turn> source,string query,bool spontaneous)
    {
        var turns=source.ToArray();
        var words=Terms(query).Where(Useful).ToHashSet();
        var selected=turns.Take(Math.Max(0,turns.Length-12)).Where(t=>t.role=="user")
            .Select((t,i)=>{
                var keys=Terms(t.content);
                int score=keys.Count(words.Contains)*5;
                if(Facts.IsMatch(t.content)) score+=2;
                if(spontaneous && keys.Count(Useful)>=2) score+=1;
                return (t,i,score);
            }).Where(x=>x.score>0).OrderByDescending(x=>x.score).ThenByDescending(x=>x.i)
            .DistinctBy(x=>x.t.content).Take(4).OrderBy(x=>x.i)
            .Select(x=>new Turn("user","[Earlier conversation] "+x.t.content[..Math.Min(480,x.t.content.Length)]));
        return selected.Concat(turns.TakeLast(12));
    }
    internal void Clear()
    {
        initialized=false;
        if(!Directory.Exists(Path.GetDirectoryName(Database))) return;
        foreach(string file in new[]{path+".tmp",path,Database+"-journal",Database+"-wal",Database+"-shm",Database})
            File.Delete(file);
    }
}
