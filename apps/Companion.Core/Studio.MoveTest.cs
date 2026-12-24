using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;

namespace Companion;

public partial class Studio
{
    // Exercise a separate Studio HWND with the same preview and status paths.
    // The test moves only its own window. No global cursor input or desktop capture.
    private static class MoveTest
    {
        [DllImport("winmm.dll")] internal static extern uint timeBeginPeriod(uint ms);
        [DllImport("winmm.dll")] internal static extern uint timeEndPeriod(uint ms);
        [StructLayout(LayoutKind.Sequential)] internal struct Rect { public int Left,Top,Right,Bottom; }
        [DllImport("user32.dll")] internal static extern bool GetWindowRect(nint h,out Rect bounds);
        [DllImport("user32.dll")] internal static extern bool SetWindowPos(nint h,nint z,int x,int y,int w,int height,uint flags);
        [DllImport("user32.dll")] internal static extern nint SendMessageW(nint h,uint m,nint a,nint b);
    }
    internal static int VerifyMove(string result)
    {
        var app=new Application{ShutdownMode=ShutdownMode.OnExplicitShutdown};
        app.Startup+=async (_,_)=>{
            try {
                var studio=new Studio((_,_)=>{}) {ShowInTaskbar=false,ShowActivated=false,Title="Companion Studio · Movement test"};
                studio.ConnectPreview(Guid.NewGuid().ToString("N"));
                studio.ReadLibrary();
                studio.selected=studio.Current=studio.models.First().Id;
                studio.Refresh();
                studio.Navigate(1);
                studio.Show();
                var h=new WindowInteropHelper(studio).Handle;
                if(!MoveTest.GetWindowRect(h,out var rect)) throw new InvalidOperationException("No test window");
                var view=studio.view!;
                var image=new TransformedBitmap(studio.images[studio.Current],new ScaleTransform(.4,.4));
                var buffer=new byte[Side*Side*4];
                int width=Math.Min(image.PixelWidth,Side),height=Math.Min(image.PixelHeight,Side);
                image.CopyPixels(new Int32Rect(0,0,width,height),buffer,Side*4,((Side-width)/2)*4);
                view.WriteArray(16,buffer,0,buffer.Length);
                view.Write(8,studio.Current);
                int serial=0;
                var producer=new DispatcherTimer{Interval=TimeSpan.FromMilliseconds(32)};
                producer.Tick+=(_,_)=>{if(view.ReadInt32(0)!=0) view.Write(4,serial+=2);};
                producer.Start();
                await Task.Delay(850);
                if(studio.liveFrames==0) throw new InvalidOperationException("No live preview");
                using var process=Process.GetCurrentProcess();
                var gaps=new List<double>();
                var costs=new List<double>();
                var info=$"Window {rect.Right-rect.Left}x{rect.Bottom-rect.Top}, DPI {VisualTreeHelper.GetDpi(studio).PixelsPerInchX}, tier {RenderCapability.Tier>>16}, layered {studio.AllowsTransparency}";
                var startCPU=process.TotalProcessorTime;
                int before=studio.liveFrames;
                if(studio.AllowsTransparency) throw new InvalidOperationException("Studio must use the opaque window path");
                MoveTest.SendMessageW(h,0x0231,0,0);
                var watch=Stopwatch.StartNew();
                double last=0;
                // Absolute target times, dropping missed updates instead of queueing a backlog.
                await Task.Run(()=>{
                    double due=0;
                    while(watch.Elapsed.TotalSeconds<3) {
                        if(watch.Elapsed.TotalMilliseconds<due) { Thread.Sleep(1); continue; }
                        double enqueue=watch.Elapsed.TotalMilliseconds;
                        due+=1000.0/180;
                        if(due<=enqueue) due=enqueue+1000.0/180;
                        studio.Dispatcher.Invoke(()=>{
                            int x=rect.Left+(int)(96*Math.Sin(enqueue*.00628));
                            if(!MoveTest.SetWindowPos(h,0,x,rect.Top,0,0,0x15)) throw new InvalidOperationException("Move failed");
                            if((int)(enqueue/100)>(int)(last/100))
                                studio.Status([0x50,1,2,(byte)(enqueue/32),2,0,0,0]);
                            var t=watch.Elapsed.TotalMilliseconds;
                            gaps.Add(t-last); last=t; costs.Add(t-enqueue);
                        },DispatcherPriority.Input);
                    }
                });
                double duration=watch.Elapsed.TotalSeconds;
                double cpu=(process.TotalProcessorTime-startCPU).TotalMilliseconds;
                int during=studio.liveFrames;
                if(during<=before) throw new InvalidOperationException("Preview stalled during drag");
                MoveTest.SendMessageW(h,0x0232,0,0);
                await Task.Delay(480);
                if(studio.liveFrames<=during || view.ReadInt32(0)!=1) throw new InvalidOperationException("Preview did not resume");
                producer.Stop();
                gaps.Sort(); costs.Sort();
                File.WriteAllLines(result,[info,$"{gaps.Count} moves in {duration:F2}s, CPU {cpu:F0}ms, p95 gap {gaps[(int)(gaps.Count*.95)]:F2}ms, worst gap {gaps.Last():F2}ms, p95 dispatch + position {costs[(int)(costs.Count*.95)]:F2}ms",$"Preview frames during {during-before}, after {studio.liveFrames-during}"]);
                app.Shutdown(0);
            } catch(Exception ex) { File.WriteAllText(result,ex.ToString()); app.Shutdown(1); }
        };
        // Keep the benchmark's 180 Hz pacer independent of the default 15.6 ms sleep quantum.
        bool precise=MoveTest.timeBeginPeriod(1)==0;
        try { return app.Run(); }
        finally { if(precise) MoveTest.timeEndPeriod(1); }
    }
}
