using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;

namespace Companion;

public partial class SearchPicker
{
    internal Func<Uri,Action,CancellationToken,Task> PlaySample=VoiceSamples.Play;
    private CancellationTokenSource? sample;
    private Button? playing;

    internal static Button? FindSampleButton(DependencyObject root)
    {
        if(root is Button {Name:"SampleButton"} button) return button;
        for(int i=0;i<VisualTreeHelper.GetChildrenCount(root);i++)
            if(FindSampleButton(VisualTreeHelper.GetChild(root,i)) is Button result) return result;
        return null;
    }
    private static bool IsSampleHit(DependencyObject hit)
    {
        for(DependencyObject? p=hit;p is Visual && p is not ListBoxItem;p=VisualTreeHelper.GetParent(p))
            if(p is Border {Name:"SampleArea"} || p is Button {Name:"SampleButton"}) return true;
        return false;
    }
    private void SampleDown(object sender,MouseButtonEventArgs e)
    {
        // The disabled glyph must not turn into a selection target.
        if(sender is Border {DataContext:Voice {HasSample:false}}) e.Handled=true;
    }
    private void ClickSample(object sender,RoutedEventArgs e)
    {
        e.Handled=true;
        ToggleSample((Button)sender);
    }
    internal void StopSample()
    {
        if(sample==null) return;
        var old=sample;
        sample=null;
        ResetSample();
        old.Cancel();
    }
    private void ResetSample()
    {
        if(playing!=null) playing.Tag=null;
        playing=null;
        SampleStatus.Text="Samples · No credits";
    }
    private async void ToggleSample(Button button)
    {
        if(!IsDropDownOpen || button.DataContext is not Voice voice) return;
        bool toggle=playing==button;
        StopSample();
        if(toggle) return;
        if(voice.Sample==null) { SampleStatus.Text="No sample available"; return; }
        using var op=new CancellationTokenSource();
        sample=op;
        playing=button;
        button.Tag="Playing";
        SampleStatus.Text="Loading sample…";
        string? error=null;
        try {
            await PlaySample(voice.Sample,()=>{
                if(sample==op) SampleStatus.Text="Playing · "+voice.Name;
            },op.Token);
        } catch(OperationCanceledException) when(op.IsCancellationRequested) {
        } catch(Exception) {
            error="Sample unavailable";
        } finally {
            if(sample==op) {
                sample=null;
                ResetSample();
                if(error!=null) SampleStatus.Text=error;
            }
        }
    }
}
