using System.Text.RegularExpressions;

namespace Companion;

// Resolve the old model-bound files once. Persist only their basename so
// changing a mesh, importing a new one or removing the old mesh cannot
// move the conversation. The encrypted archive stays in its original file.
internal sealed class CompanionStore
{
    private readonly string path;
    internal ConversationMemory Memory {get;}
    internal Profile Load()=>Profile.Load(path);
    internal void Save(Profile profile)=>profile.Save(path);

    private CompanionStore(string directory,string key)
    {
        path=Path.Combine(directory,key+".json");
        Memory=new ConversationMemory(Path.ChangeExtension(path,".memory"));
    }

    internal static CompanionStore Open(uint initialModel,string? directory=null)
    {
        directory??=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
            "Companion","conversation");
        Directory.CreateDirectory(directory);
        string marker=Path.Combine(directory,"companion.id");
        if(!File.Exists(marker)) {
            // Prefer the model in use. When upgrading with a new model selected,
            // fall back to the most recently used profile. Never fuse old chats.
            var legacy=new DirectoryInfo(directory).EnumerateFiles()
                .Where(f=>Regex.IsMatch(f.Name,@"^[0-9A-Fa-f]{8}\.(json|memory(\.sqlite3)?)$"))
                .OrderByDescending(f=>f.Name.StartsWith(initialModel.ToString("X8")+".",StringComparison.OrdinalIgnoreCase))
                .ThenByDescending(f=>f.LastWriteTimeUtc).FirstOrDefault();
            string key=legacy?.Name[..8]??"main";
            string temp=marker+"."+Guid.NewGuid().ToString("N")+".tmp";
            File.WriteAllText(temp,key);
            try { File.Move(temp,marker); }
            catch(IOException) when(File.Exists(marker)) { File.Delete(temp); }
        }
        string selected=File.ReadAllText(marker).Trim();
        if(selected!="main" && !Regex.IsMatch(selected,@"\A[0-9a-fA-F]{8}\z"))
            throw new UserError("Could not open your companion profile. Check companion.id.");
        return new CompanionStore(directory,selected);
    }
}
