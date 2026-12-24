global using System.IO;
global using System.Net.Http;
using System.Diagnostics;
using System.IO.Pipes;
using System.Windows;

namespace Companion;

internal readonly record struct Frame(byte Stage=0,byte Seq=0,byte Mood=0,byte Gesture=0,byte Shape=0,byte Volume=0)
{
    public byte[] Bytes()=>[0x56,1,Stage,Seq,Mood,Gesture,Shape,Volume];
}
internal sealed class Bridge : IDisposable
{
    private readonly NamedPipeServerStream pipe;
    private readonly Process parent;
    internal Action<byte,byte,uint>? Received;
    internal Func<Frame>? Current;
    internal Action<byte[]>? PanelStatus;
    private readonly Queue<byte[]> actions=new();
    internal void Post(byte operation,uint value)
    {
        byte[] msg=[0x4D,1,operation,0,0,0,0,0];
        BitConverter.TryWriteBytes(msg.AsSpan(4),value);
        actions.Enqueue(msg);
    }
    internal Bridge(string session,int parentId)
    {
        parent=Process.GetProcessById(parentId);
        parent.Exited+=(_,_)=>Environment.Exit(0);
        parent.EnableRaisingEvents=true;
        pipe=new NamedPipeServerStream("Companion-Voice-"+session,PipeDirection.InOut,1,PipeTransmissionMode.Byte,
            PipeOptions.Asynchronous|PipeOptions.CurrentUserOnly,4096,4096);
    }
    internal async Task Run()
    {
        using var timeout=new CancellationTokenSource(TimeSpan.FromSeconds(14));
        await pipe.WaitForConnectionAsync(timeout.Token);
        var buffer=new byte[8];
        var input=pipe.ReadExactlyAsync(buffer).AsTask();
        while(!parent.HasExited) {
            if(input.IsCompleted) {
                await input;
                if(buffer[1]!=1) return;
                if(buffer[0]==0x43) Received?.Invoke(buffer[2],buffer[3],BitConverter.ToUInt32(buffer,4));
                else if(buffer[0] is 0x53 or 0x45 or 0x50) PanelStatus?.Invoke(buffer);
                else return;
                input=pipe.ReadExactlyAsync(buffer).AsTask();
            }
            while(actions.TryDequeue(out var action)) await pipe.WriteAsync(action);
            await pipe.WriteAsync((Current?.Invoke()??default).Bytes());
            await Task.WhenAny(input,Task.Delay(25));
        }
    }
    public void Dispose() { pipe.Dispose(); parent.Dispose(); }
}

internal static class Program
{
    internal static string? InstalledGallery { get; private set; }
    [STAThread]
    static int Main(string[] args)
    {
        if(args.Length==3 && args[0]=="--listen-test") return Chat.VerifyListening(args[1],args[2]);
        if(args.Length==2 && args[0]=="--friend-test") return Chat.VerifyFriends(args[1]);
        if(args.Length==3 && args[0]=="--speech-test") {
            try { SpeechCheck.Run(args[1],args[2]).GetAwaiter().GetResult(); return 0; }
            catch(Exception e) { File.AppendAllText(args[2],e.GetType().Name+" "+e.Message); return 1; }
        }
        if(args.Length==2 && args[0]=="--studio-move-test") return Studio.VerifyMove(args[1]);
        if(args.Length==2 && args[0]=="--studio-test") return Studio.Verify(args[1]);
        if(args.Length==2 && args[0]=="--self-test") return SelfTest.Run(args[1]);
        if(args.Length is not (3 or 4) || !Guid.TryParseExact(args[0],"N",out _) || !int.TryParse(args[1],out int pid)) return 2;
        if(args.Length==4) InstalledGallery=Path.GetFullPath(args[3]);
        try {
            using var bridge=new Bridge(args[0],pid);
            var app=new Application { ShutdownMode=ShutdownMode.OnExplicitShutdown };
            app.Startup+=async (_,_)=>{
                try {
                    if(args[2]=="verify") {
                        var timer=new Stopwatch();
                        Studio.VerifyBridge(bridge,timer);
                        bridge.Current=()=>timer.Elapsed.TotalSeconds switch {
                            <.1 => default, <.8 => new Frame(1,1), <3.3=>new Frame(3,1,2,2,3,155),
                            <5.9 =>new Frame(3,2,5,5,4,140), _=>default };
                    } else {
                        var panel=new Studio(bridge.Post);
                        panel.ConnectPreview(args[0]);
                        if(args[2]=="studio-test") {
                            // Run UI automation without opening a real conversation profile.
                            app.MainWindow=panel;
                            bridge.Received=panel.Command;
                            bridge.Current=()=>default;
                            panel.ShowActivated=false;
                            panel.ShowInTaskbar=false;
                            panel.Opacity=0;
                            bridge.PanelStatus=data=>{
                                if(data[0]==0x53) panel.RecordDesktop(data);
                                panel.Status(data);
                            };
                            _=panel.VerifyLive();
                        } else {
                            var chat=new Chat { OverlayProcess=pid };
                            app.MainWindow=chat;
                            bridge.PanelStatus=data=>{ panel.Status(data); chat.DesktopStatus(data); };
                            panel.ChatRequested=cmd=>chat.Command(cmd,panel.Posture,panel.Current);
                            bridge.Received=(cmd,activity,id)=>{
                                chat.Command(cmd,activity,id);
                                panel.Command(cmd,activity,id);
                            };
                            bridge.Current=chat.State;
                        }
                    }
                    await bridge.Run();
                } catch(Exception) { /* Parent exited or the pipe closed. */ }
                finally { app.Shutdown(); }
            };
            return app.Run();
        } catch { return 1; }
    }
}
