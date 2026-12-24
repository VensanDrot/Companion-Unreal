using System.Text;
using System.Security.Cryptography;
using System.Text.Json;
using System.Diagnostics;
using System.Windows;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace Companion;

public partial class Chat
{
    // Exercise the real dispatcher and window renderer with synthetic data only.
    // Never enumerate other apps, touch saved profiles or make network requests.
    internal static int VerifyFriends(string folder)
    {
        Directory.CreateDirectory(folder);
        string report=Path.Combine(folder,"checks.txt");
        File.WriteAllText(report,"");
        void Check(bool ok,string label) {
            if(!ok) throw new InvalidOperationException(label);
            File.AppendAllText(report,"PASS "+label+Environment.NewLine);
        }
        var app=new Application{ShutdownMode=ShutdownMode.OnExplicitShutdown};
        app.Startup+=async (_,_)=>{
            try {
                var fake=new SelfTest.Fake{StrictCount=false};
                using var http=new HttpClient(fake);
                var cloud=new Providers(http,s=>s=="OpenAI"?"open":"voice");
                string tmp=Path.Combine(folder,Guid.NewGuid().ToString("N")+".memory");
                var store=new ConversationMemory(tmp);
                var trial=new ConversationMemory(tmp+".old");
                var legacy=Enumerable.Range(1,240).Select(i=>new Turn(i%2==1?"user":"assistant","Message "+i)).ToArray();
                legacy[0]=new("user","The telescope project is named Nebula");
                File.WriteAllBytes(tmp+".old",ProtectedData.Protect(JsonSerializer.SerializeToUtf8Bytes(legacy),null,DataProtectionScope.CurrentUser));
                var clock=Stopwatch.StartNew();
                Check(trial.Read().SequenceEqual(legacy.TakeLast(60)) && trial.Read(3)[0]==legacy[0],"previous archive migration");
                File.AppendAllText(report,"Migrated 240 messages in "+clock.ElapsedMilliseconds+" ms\n");
                trial.Append(Enumerable.Range(241,1000).Select(i=>new Turn("user","Newer chat "+i)).ToArray());
                trial=new ConversationMemory(tmp+".old");
                Check(Enumerable.Range(0,21).Sum(page=>trial.Read(page).Count)==1240,"no truncation or duplicate import across 1,240 messages");
                Check(trial.Read(0,"NEBULA telescope").Single()==legacy[0] && trial.Read(0,"Nebula unrelated").Count==0,"search whole archive");
                Check(ConversationMemory.Context(trial.Recall("What was the telescope called?",false).Concat(trial.Read()),"telescope",false)
                    .Any(t=>t.content.Contains("Nebula")),"recall past old cutoff");
                Check(!Encoding.UTF8.GetString(File.ReadAllBytes(trial.Database)).Contains("Nebula"),"search terms and text protected");
                trial.Append(Enumerable.Range(1241,8760).Select(i=>i%2==1?
                    new Turn("user",$"I spent the afternoon working on project {i}. Can we look at the character movements together this evening?"):
                    new Turn("assistant",$"Sure, let's see how that new animation feels. Did the changes to scene {i} help with her footsteps?")).ToArray());
                clock.Restart();
                Check(trial.Recall("What about the telescope?",false).Contains(legacy[0]) &&
                    trial.Read(166)[0]==legacy[0],"oldest turn searchable after 10,000 messages");
                File.AppendAllText(report,$"Synthetic archive of 10,000 messages uses {new FileInfo(trial.Database).Length} bytes. Recall and oldest page took {clock.ElapsedMilliseconds} ms."+Environment.NewLine);
                trial.Clear();
                Check(!File.Exists(trial.Database) && !File.Exists(tmp+".old"),"clear migrated archive");
                var directory=Path.Combine(folder,Guid.NewGuid().ToString("N"));
                var legacyProfile=new Profile(Name:"Mira",VoiceId:"example",CheckIns:3);
                legacyProfile.Save(Path.Combine(directory,"0000002A.json"));
                var oldChat=new ConversationMemory(Path.Combine(directory,"0000002A.memory"));
                oldChat.Append(new Turn("user","Preserve this older chat"));
                var shared=CompanionStore.Open(42,directory);
                var reopened=CompanionStore.Open(99,directory);
                Check(reopened.Load()==legacyProfile && reopened.Memory.Read().Single().content=="Preserve this older chat",
                    "legacy profile and history survive relaunch with another model");
                var chat=new Chat(cloud){avatar=42,account=shared,memory=store,hasAI=true,hasKey=p=>p=="OpenAI",profile=legacyProfile,
                    notificationsAllowed=()=>true,ShowActivated=false,ShowInTaskbar=false,Title="Companion · Offline test"};
                app.MainWindow=chat;
                chat.heartbeat.Stop();
                chat.Reset();
                void Shot(string file) {
                    chat.UpdateLayout();
                    var view=(FrameworkElement)chat.Content;
                    var pixels=new RenderTargetBitmap((int)chat.ActualWidth,(int)chat.ActualHeight,96,96,PixelFormats.Pbgra32);
                    pixels.Render(view);
                    var png=new PngBitmapEncoder();
                    png.Frames.Add(BitmapFrame.Create(pixels));
                    using var stream=File.Create(Path.Combine(folder,file+".png"));
                    png.Save(stream);
                }
                chat.DesktopStatus([0x53,1,63,1,0,0,0,0]);
                chat.clock.Reset(DateTime.UtcNow.AddMinutes(-10),3);
                chat.Draft.Text="typing";
                chat.CheckIn(false);
                Check(fake.Requests==0,"no interruption while typing");
                chat.Draft.Clear();
                chat.posture=2; chat.CheckIn(true);
                chat.posture=0; chat.notificationsAllowed=()=>false; chat.CheckIn(false);
                Check(fake.Requests==0,"posture and quiet state");
                chat.notificationsAllowed=()=>true;
                chat.CheckIn(false);
                for(int n=0;n<40 && chat.greeting==null;n++) await Task.Delay(50);
                Check(fake.Requests==1 && fake.Images==0 && chat.greeting!=null && chat.State().Stage==3 && !chat.IsVisible,"hidden check-in and gesture");
                chat.Cancel();
                Check(chat.greeting==null && chat.State().Stage==0,"dismissal");
                await chat.Converse("My telescope is named Andromeda.");
                Check(chat.history.Count==3 && new ConversationMemory(tmp).Read().SequenceEqual(chat.history),"reload encrypted history");
                Check(!Encoding.UTF8.GetString(File.ReadAllBytes(store.Database)).Contains("Andromeda") &&
                    new ConversationMemory(tmp+"-other").Read().Count==0,"encrypted and isolated");
                chat.Reset();
                chat.View(false);
                chat.Draft.Text="Unsent draft";
                chat.Command(0,1,99);
                Check(chat.Draft.Text=="Unsent draft" && chat.history.Count==3 && chat.profile==legacyProfile &&
                    chat.memory==store && chat.avatar==99,"model switch preserves draft, voice and conversation");
                chat.Draft.Clear();
                chat.Command(0,0,42);
                chat.Show();
                await Task.Delay(320);
                Shot("chat");
                var indicator=new MicIndicator(0,()=>{});
                indicator.Show();
                var icons=new RenderTargetBitmap(420,105,240,240,PixelFormats.Pbgra32);
                var samples=new System.Windows.Controls.StackPanel {Orientation=System.Windows.Controls.Orientation.Horizontal};
                foreach(var state in new[]{MicState.Wake,MicState.Speech,MicState.Checking,MicState.Paused}) {
                    indicator.Indicate(state,"Sample");
                    indicator.UpdateLayout();
                    var frame=new RenderTargetBitmap(105,105,240,240,PixelFormats.Pbgra32);
                    frame.Render((FrameworkElement)indicator.Content);
                    samples.Children.Add(new System.Windows.Controls.Image {Source=frame,Width=42,Height=42});
                }
                indicator.Close();
                samples.Measure(new Size(168,42)); samples.Arrange(new Rect(0,0,168,42));
                icons.Render(samples);
                var row=new PngBitmapEncoder();
                row.Frames.Add(BitmapFrame.Create(icons));
                using(var stream=File.Create(Path.Combine(folder,"mic-states.png"))) row.Save(stream);
                chat.OpenArchive(chat,new RoutedEventArgs());
                chat.SearchText.Text="telescope";
                chat.SearchArchive(chat,new RoutedEventArgs());
                Check(chat.ArchiveRows.Children.Count==1,"history search UI");
                await Task.Delay(230);
                Shot("archive");
                chat.hasKey=_=>true;
                chat.OnToggle(chat,new RoutedEventArgs());
                chat.OnToggle(chat,new RoutedEventArgs());
                await Task.Delay(250);
                Shot("profile");
                Check(fake.VoicePages==2 && chat.Options.SelectedItem is Voice {Id:"example",Name:"Mira • Gentle"} &&
                    !chat.Options.IsDropDownOpen,"automatic paged list and saved voice name before opening Voice");
                Check(chat.settings && chat.IdentityPage.IsVisible && chat.Nickname.Text=="Mira",
                    $"single settings entry settings={chat.settings} page={chat.IdentityPage.IsVisible} tab={chat.ProfileTab.IsChecked}");
                Check(chat.ChatModelChoice.Items.Count==16 && chat.ModelCost.Text.Contains("$1.20"),"default model selector and example cost");
                chat.ChatModelChoice.IsDropDownOpen=true;
                await Task.Delay(260);
                var picker=chat.ChatModelChoice;
                var list=picker.Flyout.Child;
                list.UpdateLayout();
                var bounds=list.RenderSize;
                var menu=new RenderTargetBitmap((int)Math.Ceiling(bounds.Width),(int)Math.Ceiling(bounds.Height),96,96,PixelFormats.Pbgra32);
                menu.Render(list);
                var choices=new PngBitmapEncoder();
                choices.Frames.Add(BitmapFrame.Create(menu));
                using(var stream=File.Create(Path.Combine(folder,"models.png"))) choices.Save(stream);
                Check(picker.IsDropDownOpen && fake.Lookups==0 && picker.Results.Items.Count==16,"catalog opens locally");
                picker.Query.Text="5.6";
                Check(picker.Results.Items.Count==3,"model family filter");
                picker.Query.Text="no such model";
                picker.CommitHighlight();
                Check(picker.Empty.IsVisible && Equals(picker.SelectedItem,ChatModels.Find(ChatModels.DefaultId)),"empty search preserves the original");
                void SearchKey(System.Windows.Input.Key key) {
                    var ev=new System.Windows.Input.KeyEventArgs(System.Windows.Input.Keyboard.PrimaryDevice,
                        PresentationSource.FromVisual(picker.Query),Environment.TickCount,key) {
                        RoutedEvent=System.Windows.Input.Keyboard.PreviewKeyDownEvent
                    };
                    picker.Query.RaiseEvent(ev);
                    Check(ev.Handled,"search keyboard "+key);
                }
                SearchKey(System.Windows.Input.Key.Escape);
                Check(!picker.IsDropDownOpen,"dismiss picker");
                picker.IsDropDownOpen=true;
                await Task.Delay(220);
                Check(picker.Query.Text=="" && picker.Results.Items.Count==16,"fresh query on reopen");
                int start=picker.Results.SelectedIndex;
                SearchKey(System.Windows.Input.Key.Down);
                Check(picker.Results.SelectedIndex==start+1 && chat.ModelCost.Text.Contains("$1.20"),"keyboard highlight is independent of choice");
                picker.Listed.IsChecked=true;
                picker.Listed.RaiseEvent(new RoutedEventArgs(System.Windows.Controls.Primitives.ButtonBase.ClickEvent));
                await Task.Delay(80);
                Check(fake.Lookups==2 && picker.Results.Items.Count==2 && picker.Results.IsEnabled,"key-only filter with pagination");
                picker.Listed.IsChecked=false;
                picker.Listed.RaiseEvent(new RoutedEventArgs(System.Windows.Controls.Primitives.ButtonBase.ClickEvent));
                Check(picker.Results.Items.Count==16 && fake.Lookups==2,"clear key filter without network");
                fake.Denied=true;
                picker.Listed.IsChecked=true;
                picker.Listed.RaiseEvent(new RoutedEventArgs(System.Windows.Controls.Primitives.ButtonBase.ClickEvent));
                await Task.Delay(90);
                Check(picker.Empty.IsVisible && picker.Results.Items.Count==16 && !picker.Listed.IsChecked.GetValueOrDefault(),"catalog stays available on permission error");
                fake.Denied=false;
                picker.Query.Text="gpt-6.1 terra";
                Check(picker.Results.Items.Count==1,"search by model ID and name");
                SearchKey(System.Windows.Input.Key.Enter);
                Check(!picker.IsDropDownOpen && Equals(picker.SelectedItem,ChatModels.Find("gpt-6.1-terra")),"search commit");
                Check(chat.ModelCost.Text.Contains("$1.50") && reopened.Load().ChatModel=="gpt-6.1-terra","price and conversation model auto-save");
                double width=chat.Width,height=chat.Height;
                chat.Width=chat.MinWidth;
                chat.Height=chat.MinHeight;
                await Task.Delay(210);
                Shot("compact");
                Check(picker.ActualWidth>=290 && chat.SettingsScroll.ScrollableHeight>0,"compact layout scrolls");
                chat.Width=width;
                chat.Height=height;
                chat.Nickname.Text="Nova";
                var peer=System.Windows.Automation.Peers.UIElementAutomationPeer.CreatePeerForElement(chat.VoiceTab);
                var selection=(System.Windows.Automation.Provider.ISelectionItemProvider)peer.GetPattern(System.Windows.Automation.Peers.PatternInterface.SelectionItem);
                selection.Select();
                Check(chat.VoicePage.IsVisible && !chat.IdentityPage.IsVisible,"voice tab accessible through selection");
                Check(chat.PillOffset.HasAnimatedProperties==SystemParameters.ClientAreaAnimation,"tab slide respects Windows animation preference");
                await Task.Delay(220);
                Shot("voice");
                double[] heights=[chat.Options.Face.ActualHeight,chat.LanguageChoice.Face.ActualHeight,
                    chat.MoodChoice.ActualHeight,chat.ModelChoice.ActualHeight,chat.SendChoice.ActualHeight];
                Check(heights.All(h=>Math.Abs(h-40)<1) && Math.Abs(chat.Options.Face.ActualWidth-chat.ModelChoice.ActualWidth)<1 &&
                    Math.Abs(chat.LanguageChoice.Face.ActualWidth-chat.SendChoice.ActualWidth)<1,
                    "equal dropdown dimensions "+string.Join(", ",heights));
                chat.SendChoice.BringIntoView();
                await Task.Delay(60);
                Shot("microphone");
                chat.SettingsScroll.ScrollToTop();
                chat.LanguageChoice.IsDropDownOpen=true;
                await Task.Delay(80);
                chat.LanguageChoice.Query.Text="Eng";
                chat.LanguageChoice.CommitHighlight();
                Check(chat.LanguageChoice.SelectedItem?.ToString()=="English","voice language selection");
                await chat.VerifyVoicePicker(fake,folder,Shot,Check);
                chat.hasKey=p=>p=="OpenAI";
                chat.SelectTab(chat.KeysTab,new RoutedEventArgs());
                await Task.Delay(225);
                Shot("keys");
                foreach(var tab in new[]{chat.ScreensTab,chat.ProfileTab,chat.KeysTab,chat.VoiceTab}) {
                    chat.SelectTab(tab,new RoutedEventArgs());
                    await Task.Delay(25);
                }
                chat.SelectTab(chat.CheckInTab,new RoutedEventArgs());
                await Task.Delay(200);
                Check(chat.CheckInPage.IsVisible && !chat.IdentityPage.IsVisible && !chat.VoicePage.IsVisible &&
                    chat.Nickname.Text=="Nova" && Math.Abs(chat.PillOffset.X-chat.TabStrip.ActualWidth*2/5)<1.0 &&
                    Math.Abs(chat.TabBody.Opacity-1)<0.01,"rapid tab changes preserve draft and settle");
                Shot("friends");
                Check(reopened.Load() is { VoiceId:"def",Name:"Nova",Language:"en" },"edits survive before Save and chat");
                chat.OnToggle(chat,new RoutedEventArgs());
                Check(reopened.Load().VoiceId=="def","chosen voice ID survives saving");
                Check(!chat.settings && reopened.Load().Name=="Nova" && chat.NameCaption.Text.Contains("Nova") &&
                    chat.TitleText.Text=="Nova" && chat.history.Count==3,"saving across tabs changes one name and wake word");
                Check(reopened.Load().ChatModel=="gpt-6.1-terra" && chat.Sub.Text.Contains("GPT-6.1 Terra") &&
                    reopened.Load().SpeechModel==legacyProfile.SpeechModel,"model selection saved independently of speaking voice");
                chat.Command(7,0,99);
                chat.UpdateLayout();
                Check(chat.CheckInPage.IsVisible && chat.Nickname.Text=="Nova","direct link to check-in tab");
                chat.OpenScreenOptions(chat,new RoutedEventArgs());
                await Task.Delay(240);
                Shot("screens");
                chat.EveryMessage.IsChecked=true;
                chat.ChangeMessageSharing(chat,new RoutedEventArgs());
                Check(chat.ShareState.Text=="Off" && !chat.MessageScreens && chat.ShareStatus.Text.Contains("Still off") && !chat.React.IsEnabled,"explicit sharing state when preselected");
                Shot("screens-waiting");
                chat.EveryMessage.IsChecked=false;
                Check(chat.ImageEstimateNote.Text.Contains("GPT-6.1 Terra") &&
                    chat.ImageEstimate.Text==WindowShare.Estimate(1280,ChatModels.Find("gpt-6.1-terra")!),"model-specific screenshot estimate");
                Check(chat.ScreensPage.IsVisible && !chat.MessageScreens && chat.ScreenLimit==1280,"screen settings have safe defaults");
                Check(WindowShare.Dimensions(5120,2880,768)==(768,432,404) &&
                    WindowShare.Dimensions(5120,2880,1280)==(1280,720,1104) &&
                    WindowShare.Dimensions(5120,2880,1920)==(1920,1080,2448),"5K pricing at three image sizes");
                var fixture=new WindowShare(new WindowInteropHelper(chat).Handle,(uint)Environment.ProcessId,"Offline fixture");
                chat.WindowsList.ItemsSource=new[]{fixture};
                chat.WindowsList.DropDownOpened-=chat.FindWindows;
                chat.OnlyWindow.IsExpanded=true;
                await Task.Delay(80);
                chat.WindowsList.IsDropDownOpen=true;
                await Task.Delay(170);
                chat.WindowsList.Query.Text="FIXTURE";
                chat.WindowsList.CommitHighlight();
                Check(chat.WindowsList.SelectedItem is WindowShare w && w==fixture && chat.sharing==null,"window search never starts sharing");
                chat.ToggleShare(chat,new RoutedEventArgs());
                Check(chat.sharing==fixture && chat.badge!=null && fake.Images==0,"sharing requires explicit reaction");
                await chat.Converse("",true,fixture);
                Check(fake.Images==1 && chat.history.Count==4,"single own-window snapshot "+chat.Status.Text);
                Check(store.Read().Count==3 && chat.history.Last().Visual,"window reaction excluded from disk");
                chat.EndShare();
                Check(chat.badge==null && chat.sharing==null && !chat.history.Any(t=>t.Visual),"stop sharing");
                // Never access the physical desktop in this test. Stretch, encode and
                // send two rectangles from a memory bitmap through the real renderer.
                ScreenFrame[]? sent=null;
                int captures=0;
                chat.desktopCapture=(limit,token)=>{
                    Interlocked.Increment(ref captures);
                    return sent=WindowShare.TestDisplays(limit,token);
                };
                chat.ShareAll(chat,new RoutedEventArgs());
                Check(chat.sharing==WindowShare.Desktop && chat.badge!=null && sent==null && fake.Images==1,
                    "all screens waits for a requested or scheduled check-in");
                chat.Hide();
                chat.DesktopStatus([0x53,1,63,1,0,0,0,0]);
                chat.clock.Reset(DateTime.UtcNow.AddMinutes(-10),3,true);
                chat.CheckIn(false);
                for(int n=0;n<60 && chat.greeting==null && chat.operation!=null;n++) await Task.Delay(50);
                Check(chat.greeting!=null && fake.Images==3 && fake.Requests==4 && fake.LastChatModel=="gpt-6.1-terra","one scheduled request with both displays "+chat.Status.Text);
                Check(store.Read().Count==3 && sent is {Length:2} && sent.All(b=>b.Bytes.All(v=>v==0)),"discard images and omit reaction by default");
                chat.Cancel();
                chat.profile=chat.profile with { SaveReactions=true };
                chat.Show();
                await chat.Converse("",true,WindowShare.Desktop);
                Check(chat.IsVisible && chat.WindowState==WindowState.Normal && fake.Images==5 && store.Read().Count==4 &&
                    !store.Read().Last().Visual,"manual reaction restores Chat and saves only text when enabled");
                chat.View(false);
                await chat.Converse("Do you see the top screen?");
                Check(fake.Images==5 && captures==2,"reactions-only mode keeps normal chat text-only");
                chat.View(true);
                chat.OpenScreenOptions(chat,new RoutedEventArgs());
                chat.EveryMessage.IsChecked=true;
                chat.ChangeMessageSharing(chat,new RoutedEventArgs());
                chat.ScreenQuality.SelectedIndex=0;
                Shot("screens-on");
                chat.View(false);
                chat.Draft.Text="What is on the top monitor?";
                chat.OnSend(chat,new RoutedEventArgs());
                for(int i=0;i<100 && chat.operation!=null;i++) await Task.Delay(50);
                Check(fake.LastChatModel=="gpt-6.1-terra" && fake.LastPrompt=="What is on the top monitor?" && fake.LastInstructions.Contains("secondary display at (0,-800)") &&
                    fake.Images==7 && captures==3 && chat.WindowState==WindowState.Normal,"typed question with ordered display layout");
                Check(sent!=null && sent.All(b=>b.Bytes.All(v=>v==0)),"discard every submitted image");
                chat.desktopCapture=(_,_)=>throw new UserError("Disconnected");
                await chat.Converse("Keep going.");
                Check(fake.LastPrompt=="Keep going." && fake.Images==7 && chat.Status.Text.Contains("text only"),
                    "capture failure sends text without stale screenshots");
                chat.desktopCapture=WindowShare.TestDisplays;
                chat.ShareSessionChanged(chat,new Microsoft.Win32.SessionSwitchEventArgs(Microsoft.Win32.SessionSwitchReason.SessionLock));
                await Task.Delay(50);
                Check(chat.sharing==null && chat.badge==null && !chat.React.IsEnabled && chat.EveryMessage.IsChecked==false,"locking stops sharing and resets per-turn consent");
                chat.ShareAll(chat,new RoutedEventArgs());
                var pending=chat.Converse("",true,WindowShare.Desktop);
                chat.EndShare();
                await pending;
                Check(fake.Images==7 && chat.sharing==null && chat.WindowState==WindowState.Normal,"stop cancels capture");
                await chat.VerifyPreferences(directory,cloud,Check);
                store.Clear();
                Check(store.Read().Count==0,"delete history");
                app.Shutdown(0);
            } catch(Exception ex) {
                File.AppendAllText(report,"FAIL "+ex);
                app.Shutdown(1);
            }
        };
        return app.Run();
    }
}

internal sealed partial record WindowShare
{
    [System.Runtime.InteropServices.DllImport(Gdi)]
    static extern IntPtr CreateBitmap(int width,int height,uint planes,uint bits,byte[] data);
    [System.Runtime.InteropServices.DllImport(Gdi)]
    static extern bool SetWindowOrgEx(nint dc,int x,int y,nint old);
    internal static ScreenFrame[] TestDisplays(int limit,CancellationToken token)
    {
        var src=CreateCompatibleDC(0);
        var data=new byte[1500*1700*4];
        Array.Fill(data,(byte)200);
        var bitmap=CreateBitmap(1500,1700,1,32,data);
        var previous=SelectObject(src,bitmap);
        try {
            if(src==0 || bitmap==0 || previous==0) throw new Exception("Test bitmap setup");
            if(!SetWindowOrgEx(src,0,-800,0)) throw new Exception("Test origin");
            var images=RenderDisplays(src,[new Rect{T=-800,R=300,B=0},new Rect{R=1500,B=900}],limit,token);
            var widths=images.Select(image=>BitmapDecoder.Create(new MemoryStream(image.Bytes),
                BitmapCreateOptions.None,BitmapCacheOption.OnLoad).Frames[0].PixelWidth);
            if(!widths.SequenceEqual(new[]{Math.Min(1500,limit),WindowShare.Dimensions(300,800,limit).width})) throw new Exception("Unexpected display dimensions");
            return images;
        } finally {
            SelectObject(src,previous);
            DeleteObject(bitmap);
            DeleteDC(src);
        }
    }
}
