using System.Windows;
using System.Windows.Input;
using System.Windows.Threading;

namespace Companion;

public partial class Chat
{
    private static readonly string[] Languages=["auto","en","ru","uk","es","de","fr","ja"];
    private readonly DispatcherTimer captureTick=new(){Interval=TimeSpan.FromMilliseconds(100)};
    private Utterance? speech;
    private CancellationTokenSource? listening;
    private DateTime started;

    private void Record(object s,MouseButtonEventArgs e)
    {
        e.Handled=true;
        Cancel();
        if(!File.Exists(LocalSpeech.Model)) { Status.Text="Run setup-whisper.ps1 to install local Whisper."; return; }
        try {
            listening=new CancellationTokenSource();
            speech=new Utterance(profile.Language,listening.Token);
            mic=new Wave(true);
            if(!Mic.CaptureMouse()) { Cancel(); return; }
            started=DateTime.UtcNow;
            captureTick.Start();
            frame=new(1,sequence);
            LiveText.Text="Listening…";
            LiveText.Visibility=Visibility.Visible;
            Ready();
            Status.Text=profile.Dictation==1?"Pause for one second to finish   ·   Esc cancels":"Local transcription   ·   Esc cancels";
        } catch(Exception ex) { Cancel(); Status.Text=Error(ex); }
    }
    private void LostMic(object s,MouseEventArgs e) { if(mic!=null) Cancel(); }
    private void Release(object s,MouseButtonEventArgs e) { e.Handled=true; FinishRecording(); }
    private async void PollMic(object? sender,EventArgs args)
    {
        var current=speech;
        if(current==null || mic==null) return;
        try {
            mic.Drain(current);
            if(current.Full || DateTime.UtcNow-started>=TimeSpan.FromSeconds(30) || (profile.Dictation==1 && current.Paused)) {
                FinishRecording();
                return;
            }
            if(current.Partial() is { } pending) {
                var partial=await pending;
                if(current==speech && mic!=null && partial.Text.Length!=0) LiveText.Text=partial.Text;
            }
        } catch(Exception e) { MicFailure(current,e); }
    }
    private void MicFailure(Utterance current,Exception ex)
    {
        if(speech!=current) return;
        Cancel();
        Status.Text=ex is UserError ? Error(ex) : "Local Whisper could not transcribe. Check setup-whisper.ps1 and the CPU runtime.";
    }
    private async void FinishRecording()
    {
        var current=speech;
        if(current==null || mic==null) return;
        try {
            captureTick.Stop();
            mic.Drain(current,true);
            mic.Dispose(); mic=null;
            if(Mic.IsMouseCaptured) Mic.ReleaseMouseCapture();
            frame=new(2,sequence);
            Ready(); Status.Text="Finishing locally…";
            var result=await current.Finish();
            if(speech!=current) return;
            Cancel();
            if(string.IsNullOrWhiteSpace(result.Text)) { Status.Text="No clear speech heard. Try again."; return; }
            if(!result.Sendable || profile.Dictation==2 || Draft.Text.Length!=0 || !hasAI) {
                Draft.Text=(Draft.Text.TrimEnd()+" "+result.Text).Trim();
                Draft.CaretIndex=Draft.Text.Length;
                Draft.Focus();
                Status.Text=!hasAI?"Draft only. Add an OpenAI key to chat.":result.Sendable?"Review and press Enter to send.":"I'm not sure I heard that right. Check your draft.";
                return;
            }
            _=Converse(result.Text);
        } catch(Exception ex) { MicFailure(current,ex); }
    }
    private void StopMic()
    {
        captureTick.Stop();
        listening?.Cancel(); listening?.Dispose(); listening=null;
        mic?.Dispose(); mic=null;
        speech?.Dispose(); speech=null;
        if(Mic.IsMouseCaptured) Mic.ReleaseMouseCapture();
        LiveText.Text="";
        LiveText.Visibility=Visibility.Collapsed;
    }
}
