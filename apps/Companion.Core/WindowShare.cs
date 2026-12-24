using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Text;
using System.Windows;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace Companion;

internal sealed record ScreenFrame(byte[] Bytes,string Position="Shared window");

// A session explicitly shares either one HWND or all displays. A failed
// window capture must never fall back to reading the desktop.
internal sealed partial record WindowShare(IntPtr Handle,uint Pid,string Label,bool AllScreens=false)
{
    private const string User="user32.dll", Gdi="gdi32.dll";
    private delegate bool WindowProc(IntPtr hwnd,IntPtr param);
    [StructLayout(LayoutKind.Sequential)] private struct Rect { public int L,T,R,B; }
    [StructLayout(LayoutKind.Sequential)] private struct LastInput { public uint Size,Tick; }
    [DllImport(User)] static extern bool EnumWindows(WindowProc callback,IntPtr param);
    [DllImport(User)] static extern uint GetWindowThreadProcessId(IntPtr h,out uint pid);
    [DllImport(User)] static extern bool IsWindowVisible(IntPtr h);
    [DllImport(User)] static extern bool IsIconic(IntPtr h);
    [DllImport(User)] static extern IntPtr GetForegroundWindow();
    [DllImport(User,CharSet=CharSet.Unicode)] static extern int GetWindowTextW(IntPtr h,StringBuilder b,int n);
    [DllImport(User)] static extern bool GetClientRect(IntPtr h,out Rect r);
    [DllImport(User)] static extern IntPtr GetDC(IntPtr h);
    [DllImport(User)] static extern int ReleaseDC(IntPtr h,IntPtr dc);
    [DllImport(User)] static extern bool PrintWindow(IntPtr h,IntPtr dest,uint flags);
    [DllImport(Gdi)] static extern IntPtr CreateCompatibleDC(IntPtr dc);
    [DllImport(Gdi)] static extern IntPtr CreateCompatibleBitmap(IntPtr dc,int w,int h);
    [DllImport(Gdi)] static extern IntPtr SelectObject(IntPtr dc,IntPtr obj);
    [DllImport(Gdi)] static extern bool DeleteObject(IntPtr obj);
    [DllImport(Gdi)] static extern bool DeleteDC(IntPtr dc);
    [DllImport(User)] static extern bool GetLastInputInfo(ref LastInput li);
    [DllImport("shell32.dll")] static extern int SHQueryUserNotificationState(out int state);
    [DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(IntPtr h,int attr,out int value,int size);

    public override string ToString()=>Label;
    private static readonly SemaphoreSlim CaptureSlot=new(1);
    internal static bool Available()
    {
        var li=new LastInput{Size=8};
        return GetLastInputInfo(ref li) && unchecked((uint)Environment.TickCount-li.Tick)<120000
            && SHQueryUserNotificationState(out int state)==0 && state==5;
    }
    internal bool SameWindow=>AllScreens || GetWindowThreadProcessId(Handle,out uint id)!=0 && id==Pid && IsWindowVisible(Handle);
    internal bool Ready(bool automatic)=>AllScreens || SameWindow && !IsIconic(Handle) && (!automatic || Handle==GetForegroundWindow())
        && DwmGetWindowAttribute(Handle,14,out int cloaked,4)==0 && cloaked==0;
    internal static List<WindowShare> Choices()
    {
        var windows=new List<WindowShare>();
        EnumWindows((h,_)=>{
            if(!IsWindowVisible(h) || IsIconic(h)) return true;
            GetWindowThreadProcessId(h,out uint id);
            if(id==Environment.ProcessId || id==0) return true;
            var title=new StringBuilder(140);
            if(GetWindowTextW(h,title,title.Capacity)==0) return true;
            try {
                using var p=Process.GetProcessById((int)id);
                if(p.ProcessName is "UnrealEditor" or "ShellExperienceHost" or "ApplicationFrameHost" or "Companion.Core" or "LockApp") return true;
                if(title.ToString()=="Program Manager") return true;
                var target=new WindowShare(h,id,p.ProcessName+"  ·  "+title);
                if(target.Ready(false)) windows.Add(target);
            } catch(Exception e) when(e is ArgumentException or InvalidOperationException or System.ComponentModel.Win32Exception) { }
            return true;
        },0);
        return windows;
    }
    internal async Task<ScreenFrame[]> Capture(bool automatic,CancellationToken token,Func<CancellationToken,ScreenFrame[]> desktop)
    {
        if(!CaptureSlot.Wait(0)) throw new UserError("Window is still busy. Try again later.");
        var task=Task.Run(()=>{
            try {
                token.ThrowIfCancellationRequested();
                if(!Ready(automatic)) throw new UserError("Bring the shared window back first.");
                ScreenFrame[] frames=AllScreens?desktop(token):[new ScreenFrame(Render(Handle))];
                try {
                    token.ThrowIfCancellationRequested();
                    if(!Ready(automatic) || frames.Length==0) throw new UserError("No snapshot available.");
                    return frames;
                } catch {
                    foreach(var image in frames) Array.Clear(image.Bytes);
                    throw;
                }
            } finally { CaptureSlot.Release(); }
        });
        try { return await task.WaitAsync(TimeSpan.FromSeconds(3),token); }
        catch(Exception ex) when(ex is TimeoutException or OperationCanceledException) {
            // A blocking native call may finish after the request is cancelled.
            _=task.ContinueWith(t=>{
                if(t.IsCompletedSuccessfully) foreach(var frame in t.Result) Array.Clear(frame.Bytes);
                else _=t.Exception;
            },TaskScheduler.Default);
            if(ex is TimeoutException) throw new UserError("Capture timed out. Try again later.");
            throw;
        }
    }
    private static byte[] Render(IntPtr h)
    {
        const string unavailable="Can't read that window. Try a different app.";
        if(!GetClientRect(h,out var r) || r.R<100 || r.B<80 || (long)r.R*r.B>20000000) throw new UserError(unavailable);
        IntPtr origin=GetDC(h);
        if(origin==0) throw new UserError(unavailable);
        IntPtr dc=0,bitmap=0,old=0;
        try {
            dc=CreateCompatibleDC(origin);
            bitmap=CreateCompatibleBitmap(origin,r.R,r.B);
            if(dc==0 || bitmap==0 || (old=SelectObject(dc,bitmap))==0 || !PrintWindow(h,dc,3))
                throw new UserError(unavailable);
            SelectObject(dc,old); old=0;
            return Jpeg(bitmap,896,true);
        } finally {
            if(old!=0) SelectObject(dc,old);
            if(bitmap!=0) DeleteObject(bitmap);
            if(dc!=0) DeleteDC(dc);
            ReleaseDC(h,origin);
        }
    }
    private static byte[] Jpeg(IntPtr bitmap,int longest,bool checkBlank)
    {
        var source=Imaging.CreateBitmapSourceFromHBitmap(bitmap,0,Int32Rect.Empty,BitmapSizeOptions.FromEmptyOptions());
        double scale=Math.Min(1,(double)longest/Math.Max(source.PixelWidth,source.PixelHeight));
        var reduced=new TransformedBitmap(source,new ScaleTransform(scale,scale));
        var rgb=new FormatConvertedBitmap(reduced,PixelFormats.Bgr24,null,0);
        if(checkBlank) {
            var buf=new byte[rgb.PixelWidth*rgb.PixelHeight*3];
            rgb.CopyPixels(buf,rgb.PixelWidth*3,0);
            bool varied=false;
            for(int i=3;i<buf.Length;i++) if(Math.Abs(buf[i]-buf[i%3])>12) { varied=true; break; }
            Array.Clear(buf);
            if(!varied) throw new UserError("Can't read that window. Try a different app.");
        }
        var encoder=new JpegBitmapEncoder{QualityLevel=78};
        encoder.Frames.Add(BitmapFrame.Create(rgb));
        using var stream=new MemoryStream();
        encoder.Save(stream);
        return stream.ToArray();
    }
}
