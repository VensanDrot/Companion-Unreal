using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace Companion;

public partial class Chat
{
    private async Task VerifyPreferences(string directory,Providers provider,Action<bool,string> check)
    {
        hasKey=_=>true;
        View(true);
        ShowTab(VoiceTab);
        for(int i=0;i<50 && listingVoices!=null;i++) await Task.Delay(30);
        Options.SelectedItem=Options.Items.OfType<Voice>().Single(v=>v.Id=="abc");
        ModelChoice.SelectedIndex=0;
        MoodChoice.SelectedIndex=5;
        LanguageChoice.SelectedIndex=3;
        SendChoice.SelectedIndex=1;
        Frequency.SelectedIndex=2;
        ScreenQuality.SelectedIndex=2;
        Muted.IsChecked=true;
        Muted.RaiseEvent(new RoutedEventArgs(CheckBox.ClickEvent));
        PauseInvites(this,new RoutedEventArgs());
        WakeName.Text="Nomi";
        Persona.Text="A preference test";
        Nickname.Text="Noemi";
        await Task.Delay(630);
        var reopened=CompanionStore.Open(567,directory);
        var restored=reopened.Load();
        check(restored is {VoiceId:"abc", VoiceName:"Alice", Name:"Noemi", WakeAlias:"Nomi", Muted:true,
            Personality:"A preference test", PreviewMood:5, Language:"uk", Dictation:1, CheckIns:2, ImageQuality:2} &&
            restored.SpeechModel==Providers.SpeechModels[0].Id && restored.PausedUntil>DateTime.UtcNow,
            "voice, mood, model, mic, image quality, check-ins and profile persist without clicking save");
        WakeName.Text="Nami";
        Close();
        var fresh=new Chat(provider) {account=reopened,profile=reopened.Load(),hasKey=_=>true};
        fresh.heartbeat.Stop();
        fresh.View(true);
        for(int i=0;i<50 && fresh.listingVoices!=null;i++) await Task.Delay(30);
        check(fresh.Options.SelectedItem is Voice {Id:"abc",Name:"Alice"} && fresh.MoodChoice.SelectedIndex==5 &&
            fresh.ModelChoice.SelectedIndex==0 && fresh.WakeName.Text=="Nami" && fresh.Muted.IsChecked==true &&
            fresh.Nickname.Text=="Noemi" && fresh.LanguageChoice.SelectedIndex==3 && fresh.SendChoice.SelectedIndex==1 &&
            fresh.ScreenLimit==1920 && fresh.Frequency.SelectedIndex==2 && fresh.profile==reopened.Load(),
            "fresh settings window restores persisted controls and last text edit on close");
        check(fresh.sharing==null && fresh.EveryMessage.IsChecked!=true && !fresh.handsTimer.IsEnabled &&
            fresh.feed==null && fresh.OffMode.IsChecked==true,"new session starts with capture off");
    }

    private async Task VerifyVoicePicker(SelfTest.Fake fake,string folder,Action<string> shot,Action<bool,string> check)
    {
        int before=fake.Requests;
        check(Options.IsEnabled && voiceId=="example" && Options.Items.Count==4 &&
            Options.Selection.Content is Voice {Name:"Mira • Gentle"},"selected voice by ID");
        SettingsScroll.ScrollToTop();
        Options.IsDropDownOpen=true;
        await Task.Delay(240);
        var requests=new List<CancellationToken>();
        var completion=new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        Options.PlaySample=(uri,started,token)=>{
            requests.Add(token);
            started();
            return completion.Task.WaitAsync(token);
        };
        Button GetSample(string id) {
            var entry=Options.Items.OfType<Voice>().Single(x=>x.Id==id);
            var row=Options.Results.ItemContainerGenerator.ContainerFromItem(entry);
            return SearchPicker.FindSampleButton(row)??throw new Exception("No sample button");
        }
        void ClickSample(Button button) {
            button.RaiseEvent(new MouseButtonEventArgs(Mouse.PrimaryDevice,Environment.TickCount,MouseButton.Left) {
                RoutedEvent=Mouse.PreviewMouseUpEvent
            });
            button.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        }
        var first=GetSample("abc");
        var selected=GetSample("example");
        check(first.IsEnabled && selected.IsEnabled && !GetSample("LydiaAlt").IsEnabled,"sample availability per voice");
        ClickSample(selected);
        check(Options.IsDropDownOpen && Equals(selected.Tag,"Playing"),"preview highlighted row keeps menu open");
        ClickSample(first);
        check(requests.Count==2 && requests[0].IsCancellationRequested && selected.Tag==null &&
            Equals(first.Tag,"Playing") && Options.IsDropDownOpen && voiceId=="example" &&
            Options.SelectedItem is Voice {Id:"example"} && profile.VoiceId=="example","switch samples without selecting or saving");
        await Task.Delay(70);
        var list=Options.Flyout.Child;
        list.UpdateLayout();
        var size=list.RenderSize;
        var pixels=new RenderTargetBitmap((int)Math.Ceiling(size.Width),(int)Math.Ceiling(size.Height),96,96,PixelFormats.Pbgra32);
        pixels.Render(list);
        var png=new PngBitmapEncoder();
        png.Frames.Add(BitmapFrame.Create(pixels));
        using(var stream=File.Create(Path.Combine(folder,"voice-picker.png"))) png.Save(stream);
        ClickSample(first);
        check(first.Tag==null && requests[1].IsCancellationRequested && requests.Count==2,"tap playing voice to stop");
        ClickSample(first);
        completion.SetResult();
        for(int i=0;i<20 && first.Tag!=null;i++) await Task.Delay(20);
        check(first.Tag==null && Options.IsDropDownOpen,"end of clip resets play button");
        Options.PlaySample=(_,_,_)=>Task.FromException(new IOException("unavailable sample"));
        ClickSample(first);
        check(Options.SampleStatus.Text=="Sample unavailable" && first.Tag==null &&
            before==fake.Requests && voiceId=="example","broken clip never switches to paid TTS");
        Options.PlaySample=(_,started,token)=>{
            requests.Add(token);
            started();
            return Task.Delay(Timeout.Infinite,token);
        };
        ClickSample(first);
        Options.IsDropDownOpen=false;
        await Task.Delay(100);
        check(requests.Last().IsCancellationRequested,"closing dropdown stops playback");
        Options.IsDropDownOpen=true;
        await Task.Delay(210);
        ClickSample(GetSample("def"));
        Options.Query.Text="lyd";
        check(requests.Last().IsCancellationRequested,"filter change stops sample");
        check(Options.Results.Items.Count==2 && voiceId=="example","duplicate names stay distinct");
        Options.Query.Text="DEf";
        check(Options.Results.Items.Count==1,"voice ID search");
        Options.CommitHighlight();
        check(voiceId=="def" && Options.SelectedItem is Voice {Name:"Lydia"} && account!.Load() is {VoiceId:"def",VoiceName:"Lydia"},"select voice auto-saves exact ID and name");
        SetVoiceId(" abc ");
        check(Options.SelectedItem is Voice {Name:"Alice"} && fake.IdReads==0,"pasted listed ID resolves locally");
        Options.IsDropDownOpen=true;
        await Task.Delay(100);
        Options.Query.Text="privateVoice12345678";
        check(Options.UseCustom.IsVisible && profile.VoiceId=="abc","custom ID requires explicit choice");
        Options.CommitHighlight();
        for(int i=0;i<50 && lookingUpVoice!=null;i++) await Task.Delay(30);
        check(Options.SelectedItem is Voice {Name:"Maple"} && fake.IdReads==1,"pasted unlisted ID resolves by metadata");
        shot("voice-by-id");
        SetVoiceId("unlisted");
        for(int i=0;i<50 && lookingUpVoice!=null;i++) await Task.Delay(30);
        check(Options.SelectedItem==null && voiceId=="unlisted" && VoiceStatus.Text.Contains("Could not"),"missing name keeps manual ID");
        SetVoiceId("def");
        fake.Denied=true;
        await LoadVoiceList();
        check(Options.SelectedItem is Voice {Name:"Lydia"} && VoiceStatus.Text.Contains("403"),"failed refresh preserves selection");
        fake.Denied=false;
        fake.VoiceDelay=60;
        var pending=LoadVoiceList();
        SetVoiceId("example");
        await pending;
        check(Options.SelectedItem is Voice {Name:"Mira • Gentle"} && voiceId=="example","refresh respects edits");
        SetVoiceId("late");
        var late=lookingUpVoice;
        SetVoiceId("def");
        await Task.Delay(100);
        check(late!=null && late.IsCancellationRequested && Options.SelectedItem is Voice {Id:"def"} && lookupError==null,"stale name lookup cancelled");
        var old=LoadVoiceList();
        hasVoice=false;
        ResetVoices();
        await old;
        check(!Options.IsEnabled && Options.Items.Count==0 && voiceId=="def","clearing key clears names and cancels load");
        hasVoice=true;
        fake.VoiceDelay=0;
        await LoadVoiceList();
        check(fake.Requests==before && Options.SelectedItem is Voice {Id:"def"},"no preview or conversation calls while browsing");
    }
}
