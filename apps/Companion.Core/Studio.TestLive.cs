using System.Windows;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace Companion;

public partial class Studio
{
    private byte[]? lastDesktop;
    internal void RecordDesktop(byte[] buffer)=>lastDesktop=buffer.ToArray();
    // -StudioSmoke uses an isolated overlay. All commands go through the real
    // controls and pipe. Do not infer success from the local button highlight.
    internal async Task VerifyLive()
    {
        string folder=Program.InstalledGallery==null ? Path.GetFullPath(Path.Combine(AppContext.BaseDirectory,"../studio"))
            : Path.Combine(GalleryPath,"Checks");
        Directory.CreateDirectory(folder);
        var file=Path.Combine(folder,"live.txt");
        File.WriteAllText(file,"Starting Studio playback checks\n");
        void Log(string message)=>File.AppendAllText(file,message+"\n");
        void Click(Button b) {
            if(!b.IsVisible) UpdateLayout();
            if(!b.IsVisible || !b.IsEnabled) throw new Exception("Unavailable control "+b.Content);
            ((IInvokeProvider)new ButtonAutomationPeer(b)).Invoke();
        }
        async Task Wait(Func<bool> ok,string condition,int ms=12000) {
            var until=Environment.TickCount64+ms;
            while(!ok()) {
                if(Environment.TickCount64>=until) throw new Exception($"Timed out waiting for {condition}, page={page}, state={stage}, clip={clipIndex}, prop={propIndex}, queued={queuedProp}, frames={liveFrames}");
                await Task.Delay(12);
            }
        }
        async Task Tab(int n) {
            Click(tabs[n]);
            await Wait(()=>page==n,Titles[n]);
            UpdateLayout();
        }
        async Task Play(MotionItem item) {
            actions[item.Id].BringIntoView();
            Click(actions[item.Id]);
            await Wait(()=>stage==2 && clipIndex==item.Id,"play "+item.Title);
        }
        async Task Mode(int n) {
            Click(modes[n]);
            await Wait(()=>lastDesktop?[3]==n,"mode "+n);
        }
        Button Find(string label)=>FindControls<Button>(Pages).Single(b=>b.Content as string==label);
        void Capture(string name) {
            var root=(FrameworkElement)Content;
            root.UpdateLayout();
            var shot=new RenderTargetBitmap((int)root.ActualWidth,(int)root.ActualHeight,96,96,PixelFormats.Pbgra32);
            shot.Render(root);
            var png=new PngBitmapEncoder();
            png.Frames.Add(BitmapFrame.Create(shot));
            using var output=File.Create(Path.Combine(folder,name+".png"));
            png.Save(output);
        }
        try {
            await Wait(()=>IsVisible && models.Count>0 && motions.Count>0 && lastDesktop!=null,"Studio opening");
            uint original=Current;
            foreach(var m in models.Where(x=>x.Id!=original).ToArray()) {
                Click((Button)cards[m.Id].Parent);
                await Wait(()=>selected==m.Id && Hero.Source!=null,"preview "+m.Kind);
                if(Current!=original) throw new Exception("Preview switched active character");
                Click(ActivateModel);
                await Wait(()=>Current==m.Id && cards[original].IsVisible,"switch to "+m.Kind);
                Click((Button)cards[original].Parent);
                await Wait(()=>selected==original,"reselect original");
                Click(ActivateModel);
                await Wait(()=>Current==original && cards[original].IsVisible,"restore original");
                Log("Switched "+m.Kind+" and back");
            }
            await Tab(1);
            await Wait(()=>liveFrames>=2 && Hero.Source==live && rgba.Any(x=>x>128),"live avatar pixels");
            int expected=63;
            foreach(int bit in switches.Keys.ToArray()) {
                ((IToggleProvider)new ToggleButtonAutomationPeer(switches[bit])).Toggle();
                expected^=bit;
                await Wait(()=>lastDesktop?[2]==expected,"behavior "+bit);
            }
            slider!.Value=700;
            await Wait(()=>lastDesktop!=null && BitConverter.ToUInt16(lastDesktop,4)==700,"resize");
            await Mode(1);
            await Mode(2);
            await Mode(10);
            Log("Six toggles, resize, all three modes acknowledged");
            await Tab(2);
            var search=FindControls<TextBox>(Pages).Single();
            search.Text="Two-hand wave";
            UpdateLayout();
            var wave=motions.First(x=>x.Title=="Two-hand wave");
            await Play(wave);
            await Wait(()=>progress>=12,"wave playback");
            int count=liveFrames;
            byte[] initial=rgba.ToArray();
            await Wait(()=>liveFrames>count+5 && !rgba.AsSpan().SequenceEqual(initial),"motion frames");
            Capture("playing");
            Click(Find("Stop"));
            await Wait(()=>stage==0,"stop");
            search.Text="";
            UpdateLayout();
            Click(Find("Surprise me"));
            await Wait(()=>stage==2,"random");
            Log("Search, live motion, stop and shuffle succeeded");
            await Tab(3);
            for(int i=1;i<=5;i++) {
                Click(items[(uint)(40+i)]);
                await Wait(()=>stage==6 && propIndex==i,"using prop "+i);
                Log("Using "+PropNames[i]);
                if(i==2) Capture("reading");
                if(i==3) {
                    Click(items[40]); await Wait(()=>stage==0,"put away");
                }
            }
            await Tab(2);
            await Play(wave);
            Log("Motion took over from active prop");
            int n=0;
            foreach(var item in motions.ToArray()) {
                await Play(item);
                if(++n%25==0) Log("Started "+n+" motions");
            }
            Click(Find("Stop"));
            await Wait(()=>stage==0,"final stop");
            Log($"PASS {n} motion starts, {liveFrames} preview frames, five props, controls and saved characters");
            send(10,1);
        } catch(Exception e) {
            Log(e.ToString());
            send(10,0);
        }
    }
    private static IEnumerable<T> FindControls<T>(DependencyObject p) where T:DependencyObject
    {
        for(int i=0;i<VisualTreeHelper.GetChildrenCount(p);i++) {
            var child=VisualTreeHelper.GetChild(p,i);
            if(child is T match) yield return match;
            foreach(var sub in FindControls<T>(child)) yield return sub;
        }
    }
}
