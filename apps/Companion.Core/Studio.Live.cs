using System.IO.MemoryMappedFiles;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;

namespace Companion;

public partial class Studio
{
    // Private shared section with the existing premultiplied Unreal avatar pixels.
    // No desktop capture or file writes. The producer skips work on hidden tabs.
    private const int Side=640;
    private readonly byte[] rgba=new byte[Side*Side*4];
    private readonly DispatcherTimer playback=new(){Interval=TimeSpan.FromMilliseconds(32)};
    private MemoryMappedFile? section;
    private MemoryMappedViewAccessor? view;
    private WriteableBitmap? live;
    private int serial, liveFrames;
    private int stage, clipIndex=-1, propIndex, queuedProp, progress;
    private readonly Dictionary<uint,Button> actions=new();
    private readonly Dictionary<uint,Button> items=new();
    private static readonly string[] PropNames=["","Phone","Book","Coffee","Umbrella","Yo-yo"];

    internal void ConnectPreview(string session)
    {
        section=MemoryMappedFile.CreateNew(@"Local\Companion-Studio-"+session,16+rgba.Length);
        view=section.CreateViewAccessor();
        playback.Tick+=(_,_)=>ReadFrame();
        StateChanged+=(_,_)=>SetPreview();
        IsVisibleChanged+=(_,_)=>SetPreview();
        Application.Current.Exit+=(_,_)=>{playback.Stop();view.Dispose();section.Dispose();};
    }
    private void SetPreview()
    {
        bool enabled=IsVisible && WindowState!=WindowState.Minimized && page!=0 && view!=null;
        if(view!=null) view.Write(0,enabled?1:0);
        if(enabled) {
            playback.Start();
            ReadFrame();
        } else {
            playback.Stop();
            serial=0;
        }
        if(!enabled || serial==0) {
            Hero.Source=images.GetValueOrDefault(selected);
            PreviewLabel.Text="PREVIEW";
            PreviewLabel.Foreground=Paint("#635D80");
            FootShadow.Visibility=Visibility.Visible;
            Hero.Margin=new Thickness(16,22,16,24);
        }
        ShowPlayback();
    }
    private void ReadFrame()
    {
        if(view==null || page==0 || !IsVisible) return;
        int stamp=view.ReadInt32(4);
        if(stamp==0 || stamp==serial || (stamp&1)!=0 || view.ReadUInt32(8)!=Current) return;
        view.ReadArray(16,rgba,0,rgba.Length);
        Thread.MemoryBarrier();
        if(view.ReadInt32(4)!=stamp) return;
        live??=new WriteableBitmap(Side,Side,96,96,PixelFormats.Pbgra32,null);
        // A stale preview is cheaper than blocking input on a busy render thread.
        if(!live.TryLock(new Duration(TimeSpan.Zero))) return;
        try {
            Marshal.Copy(rgba,0,live.BackBuffer,rgba.Length);
            live.AddDirtyRect(new Int32Rect(0,0,Side,Side));
        } finally { live.Unlock(); }
        if(Hero.Source!=live) {
            Hero.Source=live;
            Hero.Margin=new Thickness(-10,15,-10,32);
            FootShadow.Visibility=Rendering.Visibility=Visibility.Collapsed;
            PreviewLabel.Text="●  LIVE";
            PreviewLabel.Foreground=Paint("#167857");
        }
        serial=stamp;
        liveFrames++;
    }
    private void PlaybackStatus(byte[] data)
    {
        int next=BitConverter.ToUInt16(data,4)-1;
        bool change=stage!=data[2] || next!=clipIndex || propIndex!=data[6] || queuedProp!=data[7];
        stage=data[2]; progress=data[3]; clipIndex=next; propIndex=data[6]; queuedProp=data[7];
        if(change && page>=2) noticeUntil=default;
        if(page!=0 && IsVisible) ShowPlayback(change);
    }
    private void ShowPlayback(bool highlight=true)
    {
        if(page==0) { PlaybackLabel.Visibility=Visibility.Collapsed; return; }
        string name=motions.FirstOrDefault(x=>x.Id==clipIndex)?.Title??"motion";
        string item=propIndex>0 && propIndex<PropNames.Length?PropNames[propIndex]:"Item";
        if(queuedProp>0 && queuedProp<PropNames.Length) item=PropNames[queuedProp];
        PlaybackText.Text=stage switch {
            1=>"Getting ready · "+name,
            2=>"Playing · "+name,
            3=>"Putting away prop · "+name+" next",
            4=>"After landing · "+name,
            5=>"Getting ready · "+item,
            6 or 7 when queuedProp!=0=>"Switching to "+item,
            6=>"Using · "+item,
            7=>"Putting away · "+item,
            _=>mode==10?"Staying here":mode==2?"Chasing cursor":"Exploring"
        };
        PlaybackText.ToolTip=PlaybackText.Text;
        PlaybackLabel.Visibility=Visibility.Visible;
        ElapsedBar.Width=244*progress/100.0;
        if(!highlight) return;
        foreach(var entry in actions) entry.Value.Background=entry.Key==clipIndex?Paint("#E9E4FF"):Brushes.Transparent;
        foreach(var entry in items) entry.Value.Background=entry.Key==40+(queuedProp>0?queuedProp:propIndex) && entry.Key!=40
            ?Paint("#E9E4FF"):Paint("#F7F6FC");
    }
}
