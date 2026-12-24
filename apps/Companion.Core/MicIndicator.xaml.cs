using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Threading;

namespace Companion;

internal enum MicState { Off, Paused, Wake, Open, Speech, Checking }

public partial class MicIndicator : Window
{
    private const string User="user32.dll";
    [StructLayout(LayoutKind.Sequential)] private struct Bounds { public int L,T,R,B; }
    [StructLayout(LayoutKind.Sequential)] private struct PointPx { public int X,Y; }
    [StructLayout(LayoutKind.Sequential)] private struct Monitor { public int Size; public Bounds Screen,Work; public uint Flags; }
    [DllImport(User,CharSet=CharSet.Unicode)] static extern nint FindWindowExW(nint parent,nint after,string cls,string title);
    [DllImport(User)] static extern uint GetWindowThreadProcessId(nint window,out uint pid);
    [DllImport(User)] static extern bool GetWindowRect(nint window,out Bounds bounds);
    [DllImport(User)] static extern nint MonitorFromPoint(PointPx point,uint options);
    [DllImport(User)] static extern bool GetMonitorInfoW(nint monitor,ref Monitor info);
    [DllImport(User)] static extern bool SetWindowPos(nint window,nint after,int x,int y,int w,int h,uint flags);

    private readonly DispatcherTimer follow=new(){Interval=TimeSpan.FromMilliseconds(32)};
    private readonly int parentId;
    private nint overlay,self;
    private readonly Geometry microphone;
    private static readonly Geometry Pause=Geometry.Parse("M6 2 V18 M15 2 V18");
    private static readonly Geometry Check=Geometry.Parse("M2 10 H3 M9 10 H10 M16 10 H17");
    private static readonly SolidColorBrush Mint=Ink("#90F3CE"),Night=Ink("#17222D"),Lilac=Ink("#DBC6FF"),Grey=Ink("#B7B5C8");
    private static SolidColorBrush Ink(string value)=>new((Color)ColorConverter.ConvertFromString(value));
    internal MicState State {get;private set;}
    internal bool Seated;
    internal MicIndicator(int parentId,Action stop)
    {
        InitializeComponent();
        this.parentId=parentId;
        microphone=Symbol.Data;
        Silence.Click+=(_,_)=>stop();
        var work=SystemParameters.WorkArea;
        Left=work.Left+16; Top=work.Top+16;
        SourceInitialized+=(_,_)=>{
            self=new WindowInteropHelper(this).Handle;
            if(parentId!=0) { Position(); follow.Start(); }
        };
        follow.Tick+=(_,_)=>Position();
        Closed+=(_,_)=>follow.Stop();
    }

    internal void Indicate(MicState state,string label)
    {
        string hint=label+"  ·  Click to turn off the mic";
        if(State==state && Equals(Silence.ToolTip,hint)) return;
        State=state;
        AutomationProperties.SetName(Silence,hint);
        Silence.ToolTip=hint;
        bool active=state is MicState.Speech or MicState.Checking;
        var color=state switch {MicState.Wake or MicState.Checking=>Lilac,MicState.Paused=>Grey,_=>Mint};
        Symbol.Data=state switch { MicState.Paused=>Pause,MicState.Checking=>Check,_=>microphone };
        Symbol.Width=state==MicState.Paused?10:18;
        Symbol.Height=state==MicState.Paused?14:21;
        Symbol.StrokeThickness=state is MicState.Paused or MicState.Checking?3.4:2;
        Ring.Stroke=color;
        Disk.Fill=active?color:Night;
        Symbol.Stroke=active?Night:color;
        Dot.Fill=color;
        Dot.Visibility=state is MicState.Paused or MicState.Checking?Visibility.Collapsed:Visibility.Visible;
    }

    internal static (int x,int y) Anchor(int center,int top,int size,bool seated,int left,int upper,int right,int bottom,int w,int h)
    {
        int inset=Math.Max(6,w/6);
        int dx=Math.Max(w,size*13/100);
        int x=center+dx;
        if(x+w+inset>right) x=center-dx-w;
        int y=top+size*(seated?39:18)/100-h/2;
        return (Math.Clamp(x,left+inset,Math.Max(left+inset,right-inset-w)),
                Math.Clamp(y,upper+inset,Math.Max(upper+inset,bottom-inset-h)));
    }

    // Both HWND rectangles use physical desktop coordinates, including negative
    // origins on secondary monitors. WPF adjusts our size across DPI changes.
    private void Position()
    {
        if(overlay==0) {
            while((overlay=FindWindowExW(0,overlay,"CompanionDesktopUE","Companion"))!=0) {
                GetWindowThreadProcessId(overlay,out uint owner);
                if(owner==parentId) break;
            }
        }
        if(overlay==0 || !GetWindowRect(overlay,out var a)) { overlay=0; return; }
        int center=a.L+(a.R-a.L)/2,size=a.B-a.T;
        var monitor=MonitorFromPoint(new PointPx{X=center,Y=a.T+size/2},2);
        var info=new Monitor {Size=Marshal.SizeOf<Monitor>()};
        if(!GetMonitorInfoW(monitor,ref info) || !GetWindowRect(self,out var b)) return;
        var r=info.Work;
        var (x,y)=Anchor(center,a.T,size,Seated,r.L,r.T,r.R,r.B,b.R-b.L,b.B-b.T);
        if(x!=b.L || y!=b.T) SetWindowPos(self,0,x,y,0,0,0x0015); // NOSIZE | NOZORDER | NOACTIVATE
    }
}
