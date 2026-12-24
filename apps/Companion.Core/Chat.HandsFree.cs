using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Threading;
using Microsoft.Win32;

namespace Companion;

public partial class Chat
{
    private readonly DispatcherTimer handsTimer=new(){Interval=TimeSpan.FromMilliseconds(100)};
    private Func<IAudioFeed> openFeed=()=>new Wave(capture:true,continuous:true);
    private IAudioFeed? feed;
    private CancellationTokenSource? ambientStop;
    private Utterance? ambient;
    private WakeGate? gate;
    private Utterance? finishing;
    private DateTime resumeAt,lastBufferCheck;
    internal int OverlayProcess;
    private MicIndicator? micBadge;
    private bool HearingSpeech=>ambient?.HasSpeech==true || gate?.Armed(DateTime.UtcNow)==true;
    private bool Addressed=>gate?.Armed(DateTime.UtcNow)==true || (ambient?.HasSpeech==true &&
        (profile.AlwaysListen || LiveText.Visibility==Visibility.Visible));

    private void SetupHands()
    {
        handsTimer.Tick+=PollHands;
        Draft.TextChanged+=(_,_)=>{if(Draft.Text.Length!=0 && feed!=null) PauseHands();};
        if(Application.Current!=null) Application.Current.Exit+=(_,_)=>DisableHands();
        UpdateHands();
    }
    private void UpdateHands()
    {
        bool enabled=handsTimer.IsEnabled;
        OffMode.IsChecked=!enabled;
        NameMode.IsChecked=enabled && !profile.AlwaysListen;
        AlwaysMode.IsChecked=enabled && profile.AlwaysListen;
        NameCaption.Text=profile.Name.Length<=12?$"Say “{profile.Name}”":"By name";
        NameMode.ToolTip=$"Say “{profile.Name}” before your question";
        string intro=enabled?(profile.AlwaysListen?"Listening for all clear speech.":$"Say “{profile.Name}” first, or say her name and question together."):"Choose a mode to turn on the mic. It stays on with Chat closed.";
        HandsHint.Text=intro+(profile.Dictation==2 || !hasAI?" Review transcripts in Chat before sending.":
            " Always listen sends clear speech as text to OpenAI, including nearby voices.");
        Stop.IsEnabled=operation!=null || speech!=null;
        UpdateIndicator();
    }
    private void SelectMicMode(object sender,RoutedEventArgs e)
    {
        if(sender==OffMode) { StopFromIndicator(); return; }
        bool always=sender==AlwaysMode;
        if(handsTimer.IsEnabled && always==profile.AlwaysListen) return;
        try {
            if(profile.AlwaysListen!=always) {
                PauseHands();
                SaveProfile(profile with { AlwaysListen=always });
            }
            if(!handsTimer.IsEnabled) EnableHands();
        } catch(Exception ex) { DisableHands(); Status.Text=Error(ex); }
        UpdateHands();
    }
    private void EnableHands()
    {
        if(avatar==null || handsTimer.IsEnabled) return;
        if(!IsVisible || settings || Browsing) return;
        if(!File.Exists(LocalSpeech.Model)) { Status.Text="Run setup-whisper.ps1 to install local Whisper."; return; }
        try {
            SystemEvents.SessionSwitch+=OnSessionSwitch;
            SystemEvents.PowerModeChanged+=OnPowerMode;
            handsTimer.Start();
            UpdateHands();
            _=LocalSpeech.Warm();
            PollHands(null,EventArgs.Empty);
        } catch(Exception ex) { HandsFailure(ex); }
    }
    private void OnSessionSwitch(object sender,SessionSwitchEventArgs e)
    {
        if(e.Reason is SessionSwitchReason.SessionLock or SessionSwitchReason.SessionLogoff or
            SessionSwitchReason.ConsoleDisconnect or SessionSwitchReason.RemoteDisconnect)
            Dispatcher.BeginInvoke(DispatcherPriority.Send,DisableHands);
    }
    private void OnPowerMode(object sender,PowerModeChangedEventArgs e)
    {
        if(e.Mode==PowerModes.Suspend) Dispatcher.BeginInvoke(DispatcherPriority.Send,DisableHands);
    }
    private void StopFromIndicator()
    {
        if(speech!=null) Cancel();
        DisableHands();
    }
    private void UpdateIndicator()
    {
        var state=MicState.Off;
        string label="Microphone";
        if(mic!=null) { state=MicState.Speech; label="Listening"; }
        else if(speech!=null || finishing!=null) { state=MicState.Checking; label="Transcribing locally"; }
        else if(handsTimer.IsEnabled) {
            if(feed==null) {
                state=MicState.Paused;
                label=Draft.Text.Length!=0?"Paused · review draft":"Mic paused";
            } else if(Addressed) { state=MicState.Speech; label="Listening…"; }
            else if(profile.AlwaysListen) { state=MicState.Open; label="Always listening"; }
            else { state=MicState.Wake; label=$"Waiting for “{profile.Name}”"; }
        }
        if(MicSummary.Text!=label) {
            MicSummary.Text=label;
            MicSummary.ToolTip=label;
            MicGlyph.Stroke=MicSummary.Foreground=Brush(state switch {
                MicState.Off or MicState.Paused=>"#B8B5CE", MicState.Wake or MicState.Checking=>"#D6BCFF", _=>"#9DE6D1"
            });
        }
        if(state==MicState.Off) {
            var old=micBadge;
            micBadge=null;
            old?.Close();
            return;
        }
        if(micBadge==null) {
            var indicator=new MicIndicator(OverlayProcess,StopFromIndicator);
            micBadge=indicator;
            indicator.Closed+=(_,_)=>{
                if(micBadge!=indicator) return;
                micBadge=null;
                StopFromIndicator();
            };
            indicator.Seated=posture==1;
            indicator.Indicate(state,label);
            indicator.Show();
        } else {
            micBadge.Seated=posture==1;
            micBadge.Indicate(state,label);
        }
    }
    private void DisableHands()
    {
        handsTimer.Stop();
        SystemEvents.SessionSwitch-=OnSessionSwitch;
        SystemEvents.PowerModeChanged-=OnPowerMode;
        PauseHands();
        UpdateHands();
    }
    private void PauseHands()
    {
        ambientStop?.Cancel();
        ambientStop?.Dispose(); ambientStop=null;
        feed?.Dispose(); feed=null;
        ambient?.Dispose(); ambient=null; finishing=null; gate=null;
        if(speech==null) ClearPartial();
        UpdateIndicator();
        // Don't transcribe the last syllable of a reply from the speakers.
        resumeAt=DateTime.UtcNow.AddMilliseconds(550);
    }
    private void ClearPartial()
    {
        LiveText.Text="";
        LiveText.Visibility=Visibility.Collapsed;
    }
    private void HandsFailure(Exception ex)
    {
        DisableHands();
        Status.Text=ex is UserError?Error(ex):"Hands-free stopped. Check the default microphone and local Whisper.";
        if(!IsVisible || !IsActive) Greet(Status.Text);
    }
    private void OpenHands()
    {
        gate=new WakeGate(profile.AlwaysListen,profile.Name,profile.WakeAlias);
        if(!profile.AlwaysListen && !gate.HasName) throw new UserError("Choose a spoken character name in Settings.");
        feed=openFeed();
        ambientStop=new CancellationTokenSource();
        ambient=new Utterance(profile.Language,ambientStop.Token,true);
    }
    private async void PollHands(object? sender,EventArgs args)
    {
        if(!handsTimer.IsEnabled) return;
        var now=DateTime.UtcNow;
        if(operation!=null || speech!=null || Draft.Text.Length!=0 || (IsVisible && (settings || Browsing)) || now<resumeAt) {
            if(feed!=null) PauseHands();
            UpdateIndicator();
            return;
        }
        if(finishing!=null) return;
        Utterance? current=null;
        try {
            // Discard stale device buffers if the dispatcher was suspended.
            if(feed!=null && now-lastBufferCheck>TimeSpan.FromSeconds(3)) { PauseHands(); return; }
            lastBufferCheck=now;
            if(feed==null) OpenHands();
            current=ambient!;
            bool heard=current.HasSpeech;
            feed!.Pump(current);
            if(!heard && current.HasSpeech) gate!.SpeechStarted(now);
            UpdateIndicator();
            if(current.Full || current.Paused) {
                finishing=current;
                UpdateIndicator();
                var result=current.Full?default:await current.Finish();
                if(current!=ambient) return;
                string? text=gate!.Commit(result,DateTime.UtcNow);
                finishing=null;
                current.Dispose();
                ambient=new Utterance(profile.Language,ambientStop!.Token,true);
                ClearPartial();
                UpdateIndicator();
                if(string.IsNullOrWhiteSpace(text)) return;
                if(profile.Dictation==2 || !hasAI || Draft.Text.Length!=0) {
                    PauseHands();
                    if(Draft.Text.Length==0) Draft.Text=text;
                    Status.Text="Hands-free draft. Review and press Enter to send.";
                    return;
                }
                _=Converse(text,handsFree:true);
                return;
            }
            if(current.Partial() is { } pending) {
                var part=await pending;
                if(current!=ambient || finishing!=null) return;
                string? preview=gate!.Preview(part.Text,DateTime.UtcNow);
                if(preview==null) { ClearPartial(); return; }
                LiveText.Text=preview.Length==0?"Listening…":preview;
                LiveText.Visibility=Visibility.Visible;
                UpdateIndicator();
            }
        } catch(Exception ex) {
            if(current==null || current==ambient) HandsFailure(ex);
        }
    }
}
