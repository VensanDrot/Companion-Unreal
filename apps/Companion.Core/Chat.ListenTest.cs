using System.Windows;

namespace Companion;

public partial class Chat
{
    // Isolated integration harness. Never open an input device, read credentials
    // or send HTTP to a provider. Use the same PCM sample as --speech-test.
    private sealed class FixtureFeed(byte[] pcm) : IAudioFeed
    {
        private int offset;
        public bool Closed { get; private set; }
        public void Pump(Utterance target)
        {
            if(Closed) throw new ObjectDisposedException(nameof(FixtureFeed));
            // Accelerate the sample, keeping the same 100 ms buffer boundaries.
            for(int i=0;i<4 && !target.Paused && offset<pcm.Length;i++) {
                target.Append(pcm.AsSpan(offset,3200));
                offset+=3200;
            }
        }
        public void Dispose()=>Closed=true;
    }

    internal static int VerifyListening(string fixture,string log)
    {
        File.WriteAllText(log,"");
        void Check(bool ok,string label) {
            if(!ok) throw new InvalidOperationException(label);
            File.AppendAllText(log,"PASS "+label+Environment.NewLine);
        }
        async Task Wait(Func<bool> ok,string label) {
            var deadline=DateTime.UtcNow.AddSeconds(12);
            while(!ok() && DateTime.UtcNow<deadline) await Task.Delay(20);
            Check(ok(),label);
        }
        var app=new Application{ShutdownMode=ShutdownMode.OnExplicitShutdown};
        app.Startup+=async (_,_)=>{
            try {
                var wav=File.ReadAllBytes(fixture);
                int start=wav.AsSpan().IndexOf("data"u8)+8;
                if(start<8 || BitConverter.ToInt32(wav,24)!=16000 || BitConverter.ToInt16(wav,22)!=1) throw new InvalidDataException();
                byte[] pcm=new byte[32000*8];
                Array.Copy(wav,start,pcm,0,32000*6);
                var fake=new SelfTest.Fake{StrictCount=false};
                using var http=new HttpClient(fake);
                var feeds=new List<FixtureFeed>();
                var root=Path.Combine(Path.GetDirectoryName(Path.GetFullPath(log))!,Guid.NewGuid().ToString("N"));
                var account=CompanionStore.Open(42,root);
                var chat=new Chat(new Providers(http,_=>"open")){
                    avatar=42,account=account,hasAI=true,ShowActivated=false,ShowInTaskbar=false,
                    profile=new(Remember:false,Language:"en",ChatModel:"gpt-6-luna"),
                    openFeed=()=>{var f=new FixtureFeed(pcm); feeds.Add(f); return f;}
                };
                chat.heartbeat.Stop();
                chat.Reset();
                chat.Show();
                await Task.Delay(100);
                Check(feeds.Count==0 && !chat.handsTimer.IsEnabled,"no microphone on launch");
                Check(MicIndicator.Anchor(-15,-1400,1400,false,-1920,-1440,0,0,84,84) is {x:<-90,y:<0} &&
                    MicIndicator.Anchor(4,900,700,true,0,0,1920,1080,42,42) is {x:>0,y:<1038},"indicator stays within stacked and side displays");
                int captures=0;
                chat.desktopCapture=(limit,token)=>{
                    Interlocked.Increment(ref captures);
                    return WindowShare.TestDisplays(limit,token);
                };
                chat.ShareAll(chat,new RoutedEventArgs());
                chat.EveryMessage.IsChecked=true;
                chat.ChangeMessageSharing(chat,new RoutedEventArgs());
                chat.SelectMicMode(chat.NameMode,new RoutedEventArgs());
                await Wait(()=>chat.feed!=null,"one click starts name listening");
                Check(chat.micBadge is {State:MicState.Wake,IsVisible:true} && chat.NameMode.IsChecked==true,"wake indicator");
                var initial=chat.micBadge;
                chat.Command(0,1,77);
                Check(chat.sharing==null && !chat.MessageScreens,"switching models ends screen sharing");
                chat.ShareAll(chat,new RoutedEventArgs());
                chat.EveryMessage.IsChecked=true;
                chat.ChangeMessageSharing(chat,new RoutedEventArgs());
                await Wait(()=>chat.feed!=null,"mic resumes after screen sharing change");
                Check(chat.micBadge==initial && chat.feed!=null && chat.profile.Name=="Mira","same listener across model switch");
                var first=chat.ambient;
                await Wait(()=>chat.ambient!=first,"unaddressed audio processed locally");
                Check(captures==0 && fake.Requests==0 && chat.history.Count==0 && chat.LiveText.Text.Length==0,"no API, history or caption for unrelated speech");
                chat.micBadge!.Silence.RaiseEvent(new RoutedEventArgs(System.Windows.Controls.Button.ClickEvent));
                Check(feeds.Last().Closed && chat.micBadge==null,"mic off closes source and desktop indicator");

                // The recorded fixture starts with 'And so'. Use that as the spoken name.
                chat.SaveProfile(chat.profile with {Name="And so"});
                chat.UpdateHands();
                chat.EnableHands();
                chat.Close();
                await Wait(()=>chat.history.Count==2,"addressed speech accepted with chat closed");
                Check(!chat.IsVisible && chat.greeting!=null && chat.micBadge!=null && fake.Requests==1 && fake.Images==2 && captures==1 && fake.LastChatModel=="gpt-6-luna",
                    "one addressed question with both screens and background response");
                Check(!chat.history[0].content.StartsWith("And so",StringComparison.OrdinalIgnoreCase) && chat.feed==null && feeds.Last().Closed,
                    "wake prefix removed and capture suspended during reply");
                chat.DisableHands(); chat.Cancel();
                chat.Show();
                chat.SelectMicMode(chat.AlwaysMode,new RoutedEventArgs());
                await Wait(()=>chat.LiveText.Text.Length>0,"live partial");
                Check(chat.AlwaysMode.IsChecked==true && chat.micBadge?.State==MicState.Speech,"active speech indicator");
                chat.DisableHands();
                await Task.Delay(750);
                Check(fake.Requests==1 && captures==1 && chat.feed==null,"no snapshot on partial or cancelled speech");
                chat.EnableHands();
                await Wait(()=>chat.history.Count==4,"always mode sends clear speech without a name");
                Check(fake.Requests==2 && fake.Images==4 && captures==2 && fake.LastChatModel=="gpt-6-luna" && chat.history[2].content.Length>chat.history[0].content.Length,
                    "one complete phrase per turn");
                chat.Cancel();
                chat.profile=chat.profile with {Dictation=2};
                await Wait(()=>chat.Draft.Text.Length>0,"automatic resumption and review mode");
                Check(fake.Requests==2 && captures==2 && chat.feed==null,"draft never submitted or captured automatically");
                Check(chat.micBadge?.State==MicState.Paused,"draft pauses the indicator");
                chat.SelectMicMode(chat.OffMode,new RoutedEventArgs());
                Check(chat.micBadge==null && !chat.handsTimer.IsEnabled,"off removes mic indicator");
                app.Shutdown(0);
            } catch(Exception ex) {
                File.AppendAllText(log,"FAIL "+ex);
                app.Shutdown(1);
            }
        };
        return app.Run();
    }
}
