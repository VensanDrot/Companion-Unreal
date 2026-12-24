using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;

namespace Companion;

internal static class Vault
{
    private const string Prefix = "Companion.Desktop/";
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct Credential
    {
        public uint Flags, Type;
        public string Target;
        public IntPtr Comment;
        public long Written;
        public uint Size;
        public IntPtr Blob;
        public uint Persist, Count;
        public IntPtr Attributes, Alias;
        public string User;
    }
    [DllImport("advapi32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    private static extern bool CredReadW(string target, uint type, uint flags, out IntPtr cred);
    [DllImport("advapi32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    private static extern bool CredWriteW(ref Credential cred, uint flags);
    [DllImport("advapi32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    private static extern bool CredDeleteW(string target, uint type, uint flags);
    [DllImport("advapi32.dll")]
    private static extern void CredFree(IntPtr cred);

    internal static string Get(string provider)
    {
        if (!CredReadW(Prefix+provider,1,0,out var p)) return "";
        try {
            var c=Marshal.PtrToStructure<Credential>(p);
            return Marshal.PtrToStringUni(c.Blob,(int)c.Size/2) ?? "";
        } finally { CredFree(p); }
    }
    internal static void Save(string provider,string secret)
    {
        if(string.IsNullOrWhiteSpace(secret)) return;
        secret=secret.Trim();
        if(secret.Length>1200 || secret.Any(c=>c<33 || c>126)) throw new UserError("Check the key for extra spaces or line breaks.");
        var ptr=Marshal.StringToCoTaskMemUni(secret);
        try {
            var c=new Credential { Type=1,Target=Prefix+provider,User=provider,
                Size=(uint)(secret.Length*2),Blob=ptr,Persist=2 };
            if(!CredWriteW(ref c,0)) throw new UserError("Windows could not save the key.");
        } finally { Marshal.ZeroFreeCoTaskMemUnicode(ptr); }
    }
    internal static void Forget(string provider)
    {
        if(!CredDeleteW(Prefix+provider,1,0) && Marshal.GetLastWin32Error()!=1168)
            throw new UserError("Windows could not remove the key.");
    }
}

internal sealed record Profile(string Name="Mira", string Personality="Warm, playful and curious. Enjoys gentle teasing and quiet company.",
    string VoiceId="", bool Muted=false, string SpeechModel=Providers.LegacyModel,
    bool Remember=true, int CheckIns=0, string Language="auto", int Dictation=0, bool AlwaysListen=false, string WakeAlias="", bool SaveReactions=false,
    string ChatModel=ChatModels.DefaultId, int PreviewMood=1, int ImageQuality=1, string VoiceName="",
    DateTime PausedUntil=default)
{
    internal static Profile Load(string path)
    {
        try {
            var p=JsonSerializer.Deserialize<Profile>(File.ReadAllText(path));
            if(p?.Name is {Length: >0 and <=40} && p.Personality is {Length:<=600} && p.VoiceId is {Length:<=80}) return p with {
                SpeechModel=Providers.Model(p.SpeechModel).Id, CheckIns=p.CheckIns is >=0 and <=3?p.CheckIns:0,
                Language=p.Language is "en" or "ru" or "uk" or "es" or "de" or "fr" or "ja"?p.Language:"auto",
                WakeAlias=p.WakeAlias is {Length:<=40}?p.WakeAlias:"",
                Dictation=p.Dictation is >=0 and <=2?p.Dictation:2,
                PreviewMood=p.PreviewMood>=0 && p.PreviewMood<Providers.Moods.Length?p.PreviewMood:1,
                ImageQuality=p.ImageQuality is >=0 and <=2?p.ImageQuality:1,
                VoiceName=p.VoiceName is {Length:<=200} && p.VoiceName!=p.VoiceId?p.VoiceName:""
            };
        } catch(Exception ex) when(ex is IOException or JsonException or UnauthorizedAccessException) { }
        return new();
    }
    internal void Save(string path)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        File.WriteAllText(path+".tmp",JsonSerializer.Serialize(this));
        File.Move(path+".tmp",path,true);
    }
}
internal sealed class UserError(string message):Exception(message);
