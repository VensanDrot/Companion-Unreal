using System.Text.RegularExpressions;

namespace Companion;

// A partial can drive the local listening indicator. Only Commit can authorize
// sending a turn, and it rechecks the final transcript independently.
internal sealed class WakeGate(bool always,params string?[] names)
{
    private static readonly Regex Token=new(@"[\p{L}\p{M}\p{Nd}]+",RegexOptions.CultureInvariant);
    private static readonly HashSet<string> Greetings=new(StringComparer.OrdinalIgnoreCase) {
        "hey","hi","hello","okay","ok","yo","привет","эй","слушай","привіт","hola","bonjour","hallo"
    };
    private readonly string[][] phrases=names.Where(s=>!string.IsNullOrWhiteSpace(s))
        .Select(s=>Token.Matches(s!).Select(m=>m.Value).ToArray()).Where(a=>a.Length>0)
        .OrderByDescending(a=>a.Length).ToArray();
    private DateTime until;
    private bool following;
    internal bool Armed(DateTime now)=>following || now<until;
    internal bool HasName=>phrases.Length>0;
    internal void SpeechStarted(DateTime now)=>following=now<until;

    private string? MatchName(string line)
    {
        var words=Token.Matches(line);
        if(words.Count==0) return null;
        int prefix=Greetings.Contains(words[0].Value)?1:0;
        for(int offset=0;offset<=prefix;offset++) {
            foreach(var name in phrases) {
                if(offset+name.Length>words.Count) continue;
                int i=0;
                while(i<name.Length && string.Equals(name[i],words[offset+i].Value,StringComparison.OrdinalIgnoreCase)) i++;
                if(i==name.Length) {
                    int first=offset+i;
                    return first==words.Count?"":line[words[first].Index..].Trim();
                }
            }
        }
        return null;
    }
    internal string? Preview(string line,DateTime now)=>always?line:MatchName(line)??(Armed(now)?line:null);
    internal string? Commit(Transcript result,DateTime now)
    {
        bool follow=Armed(now);
        following=false;
        until=default;
        if(!result.Sendable) return null;
        if(always) return result.Text;
        var body=MatchName(result.Text);
        if(body==null) return follow?result.Text:null;
        if(body.Length>0) return body;
        until=now.AddSeconds(8);
        return null;
    }
}
