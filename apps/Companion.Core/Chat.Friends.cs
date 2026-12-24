using Microsoft.Win32;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Threading;

namespace Companion;

internal sealed class InvitationClock
{
    private readonly Queue<DateTime> attempts=new();
    private DateTime last=DateTime.MinValue,next=DateTime.MaxValue;
    private int unanswered;
    internal DateTime PausedUntil;
    internal void Reset(DateTime now,int frequency,bool answered=false)
    {
        if(answered) unanswered=0;
        last=now;
        next=frequency switch {
            1=>now.AddMinutes(Random.Shared.Next(30,51)),
            2=>now.AddMinutes(Random.Shared.Next(12,23)),
            3=>now.AddMinutes(Random.Shared.Next(4,9)),
            _=>DateTime.MaxValue
        };
    }
    internal bool Due(DateTime now,bool inviting)
    {
        while(attempts.TryPeek(out var t) && now-t>=TimeSpan.FromHours(1)) attempts.Dequeue();
        if(now<PausedUntil || attempts.Count>=3 || next==DateTime.MaxValue) return false;
        if(unanswered>=2 && now-last<TimeSpan.FromHours(2)) return false;
        // Prefer a native wave or attention cue near the end of the interval.
        return now>=next || (inviting && now>=next.AddSeconds(-30));
    }
    internal void Commit(DateTime now,int frequency)
    {
        attempts.Enqueue(now);
        unanswered++;
        Reset(now,frequency);
    }
}

public partial class Chat
{
    private readonly DispatcherTimer heartbeat=new(){Interval=TimeSpan.FromSeconds(5)};
    private readonly InvitationClock clock=new();
    private readonly DispatcherTimer hideGreeting=new(){Interval=TimeSpan.FromSeconds(22)};
    private WindowShare? sharing;
    private Func<int,CancellationToken,ScreenFrame[]> desktopCapture=WindowShare.CaptureDesktop;
    private TextBlock? sharingTitle;
    private bool MessageScreens=>sharing?.AllScreens==true && EveryMessage.IsChecked==true;
    private int ScreenLimit=>ScreenQuality.SelectedIndex switch {0=>768,2=>1920,_=>1280};
    private Window? badge,greeting;
    private bool importing,moving,storageFailed;
    private int mode;
    private DateTime lastDesktop;
    private readonly string[] frequencies=["Check-ins off","Occasional","Friendly","Chatty"];
    private ConversationMemory? memory;
    private bool paused=>clock.PausedUntil>DateTime.UtcNow;

    private void StartFriends()
    {
        ScreenQuality.SelectedIndex=1;
        LanguageChoice.ItemsSource=new[]{"Auto-detect language","English","Russian","Ukrainian","Spanish","German","French","Japanese"};
        heartbeat.Tick+=(_,_)=>{
            if(sharing!=null && !sharing.SameWindow) { EndShare(); Status.Text="Shared window closed."; }
            if(avatar==null) return;
            Summary();
            CheckIn(false);
        };
        hideGreeting.Tick+=(_,_)=>DismissGreeting();
        heartbeat.Start();
        if(Application.Current!=null) Application.Current.Exit+=(_,_)=>EndShare();
    }
    internal void DesktopStatus(byte[] data)
    {
        if(data[0]==0x53) {
            lastDesktop=DateTime.UtcNow;
            importing=data[7]!=0;
            mode=data[3];
        } else if(data[0]==0x50) moving=data[2]!=0;
    }
    private Func<bool> notificationsAllowed=WindowShare.Available;
    private bool FreeForChat()=>!importing && !moving && mode is 1 or 10 && posture!=2 &&
        DateTime.UtcNow-lastDesktop<TimeSpan.FromSeconds(3) && Draft.Text.Length==0 &&
        !(IsVisible && (settings || Browsing)) && StudioClosed() && notificationsAllowed();
    private bool StudioClosed()=>Application.Current==null || !Application.Current.Windows.OfType<Studio>().Any(w=>w.IsVisible && w.WindowState!=WindowState.Minimized);
    private void CheckIn(bool inviting)
    {
        var now=DateTime.UtcNow;
        if(!hasAI || avatar==null || operation!=null || speech!=null || HearingSpeech || !clock.Due(now,inviting) || !FreeForChat()) return;
        clock.Commit(now,profile.CheckIns);
        _=Converse("",true,sharing?.Ready(true)==true?sharing:null,true);
    }
    private void Summary()
    {
        FriendSummary.Text=(storageFailed?"Memory error":profile.Remember?"Memory on":"Session only")+"  ·  "+
            (paused?"Paused":frequencies[profile.CheckIns])+(sharing==null?"":MessageScreens?"  ·  Screens on":"  ·  Sharing");
        if(settings && ScreensPage.IsVisible) SharingStatus();
        Snooze.Content=paused?"Resume check-ins":"Pause for 1 hour";
    }
    private void LoadPreferences()
    {
        Frequency.SelectedIndex=profile.CheckIns;
        LanguageChoice.SelectedIndex=Math.Max(0,Array.IndexOf(Languages,profile.Language));
        SendChoice.SelectedIndex=profile.Dictation;
        WakeName.Text=profile.WakeAlias;
        Remember.IsChecked=profile.Remember;
        SaveReactions.IsChecked=profile.SaveReactions;
        SharingStatus();
    }
    private void PauseInvites(object sender,RoutedEventArgs args)
    {
        bool resume=paused;
        Cancel();
        clock.PausedUntil=resume?default:DateTime.UtcNow.AddHours(1);
        SavePreferences();
        Summary();
        SharingStatus();
        Status.Text=preferenceError??(resume?"Check-ins resumed.":"Automatic check-ins paused for an hour.");
    }
    private void TryCheckIn(object sender,RoutedEventArgs args)=>RequestReaction(null);
    private void ReactNow(object sender,RoutedEventArgs args)
    {
        if(sharing!=null) RequestReaction(sharing);
    }
    private void RequestReaction(WindowShare? target)
    {
        if(!hasAI) { Status.Text="Add your OpenAI key in Settings first."; return; }
        if(operation==null) _=Converse("",true,target);
    }
    private void FindWindows(object? sender,EventArgs args)
    {
        if(sharing==null) {
            WindowsList.ItemsSource=WindowShare.Choices();
            if(WindowsList.Items.Count==0) ShareStatus.Text="Restore a window first, then reopen the list.";
        }
    }
    private void ToggleShare(object sender,RoutedEventArgs args)
    {
        if(sharing!=null) { EndShare(); return; }
        if(WindowsList.SelectedItem is not WindowShare selected || !selected.Ready(false)) {
            ShareStatus.Text="Pick a visible window from the list first."; return;
        }
        StartShare(selected);
    }
    private void ShareAll(object sender,RoutedEventArgs args)
    {
        if(sharing!=null) EndShare();
        else StartShare(WindowShare.Desktop);
    }
    private void OpenScreenOptions(object sender,RoutedEventArgs e)
    {
        ShowTab(ScreensTab);
        Ready();
    }
    private void QualityChanged(object sender,SelectionChangedEventArgs e)=>RefreshEstimate();
    private void RefreshEstimate()
    {
        if(ImageEstimate==null) return;
        if(ChatModelChoice.SelectedItem is not ChatModelOption model) {
            ImageEstimate.Text="Choose a model in Profile to estimate cost.";
            ImageEstimateNote.Text="";
            return;
        }
        try { ImageEstimate.Text=WindowShare.Estimate(ScreenLimit,model); }
        catch(UserError) { ImageEstimate.Text="Display estimate unavailable."; }
        ImageEstimateNote.Text=model.Name+" · USD for images only. "+
            (model.ApproximateVision?"Assumes 1.2 tokens per 32 px patch. Actual image billing may vary.":"Text and speech cost extra.");
    }
    private void ChangeMessageSharing(object sender,RoutedEventArgs e)
    {
        if(sharing!=null && operation!=null) Cancel();
        SharingStatus();
        Summary();
    }
    private void SharingStatus()
    {
        ShareDesktop.Content=sharing==null?"Start sharing all screens":"Stop sharing";
        ShareState.Text=sharing==null?"Off":MessageScreens?"Every message":sharing.AllScreens?"All screens":"One window";
        ShareFlag.Background=Brush(sharing==null?"#3C414E":"#216554");
        OnlyWindow.Visibility=sharing==null?Visibility.Visible:Visibility.Collapsed;
        React.IsEnabled=sharing!=null;
        MessageOptions.Visibility=DisplayQuality.Visibility=sharing is {AllScreens:false}?Visibility.Collapsed:Visibility.Visible;
        if(sharing==null) {
            ShareStatus.Text=EveryMessage.IsChecked==true?"Still off. Click Start sharing all screens to attach images.":"Sharing ends when you stop it, lock your PC or quit.";
            ShareStatus.Foreground=Brush(EveryMessage.IsChecked==true?"#FFD994":"#B8CFD1");
        } else {
            ShareStatus.Foreground=Brush("#A9E2D6");
            string label=sharing.Label.Split("  ·  ")[0];
            if(sharingTitle!=null) sharingTitle.Text=MessageScreens?"All screens  ·  Every message":"Sharing  ·  "+label;
            ShareStatus.Text=label+"  ·  "+(MessageScreens?"Messages + React now":"React now")+
                (paused?"  ·  Check-ins paused":profile.CheckIns==0?"":" + "+frequencies[profile.CheckIns].ToLowerInvariant()+" check-ins");
        }
        if(ScreensPage.IsVisible) RefreshEstimate();
    }
    private void StartShare(WindowShare selected)
    {
        Cancel();
        sharing=selected;
        if(!selected.AllScreens) EveryMessage.IsChecked=false;
        OnlyWindow.IsExpanded=false;
        try {
            SystemEvents.SessionSwitch+=ShareSessionChanged;
            SystemEvents.PowerModeChanged+=SharePowerChanged;
            badge=Card("Sharing  ·  "+selected.Label.Split("  ·  ")[0],null,("Stop sharing",EndShare));
        } catch {
            EndShare();
            ShareStatus.Text="Could not start sharing. Try again.";
            return;
        }
        SharingStatus();
        Summary();
    }
    private void ShareSessionChanged(object sender,SessionSwitchEventArgs e)
    {
        if(e.Reason is SessionSwitchReason.SessionLock or SessionSwitchReason.SessionLogoff or
            SessionSwitchReason.ConsoleDisconnect or SessionSwitchReason.RemoteDisconnect)
            Dispatcher.BeginInvoke(DispatcherPriority.Send,EndShare);
    }
    private void SharePowerChanged(object sender,PowerModeChangedEventArgs e)
    {
        if(e.Mode==PowerModes.Suspend) Dispatcher.BeginInvoke(DispatcherPriority.Send,EndShare);
    }
    private void EndShare()
    {
        if(sharing!=null) {
            SystemEvents.SessionSwitch-=ShareSessionChanged;
            SystemEvents.PowerModeChanged-=SharePowerChanged;
            Cancel();
        }
        sharing=null;
        EveryMessage.IsChecked=false;
        sharingTitle=null;
        history.RemoveAll(t=>t.Visual);
        badge?.Close(); badge=null;
        WindowsList.ItemsSource=null;
        SharingStatus();
        Summary();
    }

    private void DismissGreeting()
    {
        hideGreeting.Stop(); greeting?.Close(); greeting=null;
    }
    private void Greet(string message)
    {
        DismissGreeting();
        greeting=Card(profile.Name,message,("Reply",()=>Command(1,posture,avatar!.Value)),
            ("Pause 1 h",()=>PauseInvites(this,new RoutedEventArgs())),("Dismiss",Cancel));
        hideGreeting.Start();
    }
    private Window Card(string title,string? message,params (string Label,Action Click)[] actions)
    {
        var stack=new StackPanel();
        var line=new WrapPanel();
        foreach(var a in actions) {
            var button=new Button{Content=a.Label,Style=(Style)FindResource(typeof(Button)),FontSize=12,
                Padding=new Thickness(11,5,11,5),Margin=new Thickness(0,0,6,0)};
            button.Click+=(_,_)=>a.Click();
            line.Children.Add(button);
        }
        var heading=new TextBlock{Text=title,Foreground=Brush("#9DE6D1"),FontWeight=FontWeights.SemiBold,
            FontSize=14,TextTrimming=TextTrimming.CharacterEllipsis,VerticalAlignment=VerticalAlignment.Center};
        if(message==null) {
            sharingTitle=heading;
            var row=new DockPanel();
            DockPanel.SetDock(line,Dock.Right);
            row.Children.Add(line); row.Children.Add(heading); stack.Children.Add(row);
        } else {
            stack.Children.Add(heading);
            stack.Children.Add(new TextBlock{Text=message,TextWrapping=TextWrapping.Wrap,FontSize=15,Foreground=Brush("#F6F3FF"),Margin=new Thickness(0,6,0,12)});
            stack.Children.Add(line);
        }
        var area=SystemParameters.WorkArea;
        var card=new Window { Title="Companion",Topmost=true,ShowActivated=false,ShowInTaskbar=false,
            Width=Math.Min(350,area.Width),SizeToContent=SizeToContent.Height,WindowStyle=WindowStyle.None,
            AllowsTransparency=true,Background=System.Windows.Media.Brushes.Transparent,ResizeMode=ResizeMode.NoResize,
            Content=new Border{CornerRadius=new CornerRadius(14),Padding=new Thickness(16,12,10,12),Background=Brush("#F7212131"),
                BorderBrush=Brush("#514B68"),BorderThickness=new Thickness(1),Child=stack} };
        card.Left=area.Right-card.Width-18;
        card.Top=area.Top+16;
        if(message!=null) card.SizeChanged+=(_,_)=>card.Top=area.Bottom-card.ActualHeight-20;
        else card.Closed+=(_,_)=>{if(sharing!=null) { badge=null; EndShare(); }};
        card.Show();
        return card;
    }
}
