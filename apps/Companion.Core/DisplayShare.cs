using System.Runtime.InteropServices;

namespace Companion;

internal sealed partial record WindowShare
{
    internal static readonly WindowShare Desktop=new(0,0,"All screens",true);
    private delegate bool MonitorProc(IntPtr monitor,IntPtr dc,ref Rect rect,IntPtr data);
    [DllImport(User)] static extern bool EnumDisplayMonitors(IntPtr dc,IntPtr clip,MonitorProc callback,IntPtr param);
    [DllImport(Gdi)] static extern int SetStretchBltMode(IntPtr dc,int mode);
    [DllImport(Gdi)] static extern bool SetBrushOrgEx(IntPtr dc,int x,int y,IntPtr old);
    [DllImport(Gdi)] static extern bool StretchBlt(IntPtr dst,int x,int y,int w,int h,IntPtr src,int left,int top,int width,int height,uint rop);

    // Use the same geometry for cost previews and actual image resizing.
    // This reads only display bounds, no pixels or window contents.
    private static List<Rect> Displays()
    {
        var displays=new List<Rect>();
        bool Add(IntPtr monitor,IntPtr dc,ref Rect rect,IntPtr data)
        {
            if(rect.R>rect.L && rect.B>rect.T) displays.Add(rect);
            return true;
        }
        if(!EnumDisplayMonitors(0,0,Add,0) || displays.Count==0) throw new UserError("No active displays found.");
        return displays;
    }

    internal static (int width,int height,int tokens) Dimensions(int w,int h,int limit)
    {
        double scale=Math.Min(1,limit/(double)Math.Max(w,h));
        int width=Math.Max(1,(int)Math.Round(w*scale)),height=Math.Max(1,(int)Math.Round(h*scale));
        // The GPT-5.4 family uses 32 px patches and a 1.2 multiplier.
        // Larger presets stay within its low-detail budget. For models with
        // a 512 px low-detail ceiling, request the locally sized image instead.
        int patches=((width+31)/32)*((height+31)/32);
        return (width,height,(patches*6+4)/5);
    }
    internal static string Estimate(int limit,ChatModelOption model)
    {
        var sizes=Displays().Select(r=>Dimensions(r.R-r.L,r.B-r.T,limit)).ToList();
        int tokens=sizes.Sum(d=>d.tokens);
        decimal cost=model.CostPerThousandTurns(tokens,0);
        return FormattableString.Invariant($"{sizes.Count} {(sizes.Count==1?"display":"displays")}  ·  ~{tokens:N0} image tokens per turn  ·  ~${cost:F2} per 1,000 turns");
    }
    internal static ScreenFrame[] CaptureDesktop(int limit,CancellationToken token)
    {
        token.ThrowIfCancellationRequested();
        var displays=Displays();
        var source=GetDC(0);
        if(source==0) throw new UserError("Windows could not capture this desktop.");
        try { return RenderDisplays(source,displays,limit,token); }
        finally { ReleaseDC(0,source); }
    }

    private static ScreenFrame[] RenderDisplays(IntPtr source,IEnumerable<Rect> displays,int limit,CancellationToken token)
    {
        var images=new List<ScreenFrame>();
        try {
            foreach(var r in displays.OrderByDescending(d=>d.L==0 && d.T==0).ThenBy(d=>d.T).ThenBy(d=>d.L)) {
                token.ThrowIfCancellationRequested();
                string where=r.L==0 && r.T==0?"primary":"secondary";
                string layout=$"{where} display at ({r.L},{r.T}), {r.R-r.L}×{r.B-r.T} desktop pixels";
                images.Add(new ScreenFrame(RenderDisplay(source,r,limit),layout));
            }
            return images.ToArray();
        } catch {
            foreach(var image in images) Array.Clear(image.Bytes);
            throw;
        }
    }

    private static byte[] RenderDisplay(IntPtr source,Rect r,int limit)
    {
        int w=r.R-r.L,h=r.B-r.T;
        var (width,height,_)=Dimensions(w,h,limit);
        IntPtr dc=0,bitmap=0,old=0;
        try {
            dc=CreateCompatibleDC(source);
            bitmap=CreateCompatibleBitmap(source,width,height);
            if(dc==0 || bitmap==0 || (old=SelectObject(dc,bitmap))==0)
                throw new UserError("Unable to prepare the display snapshot.");
            SetStretchBltMode(dc,4); // HALFTONE
            SetBrushOrgEx(dc,0,0,0);
            const uint Copy=0x00CC0020,IncludeLayered=0x40000000;
            if(!StretchBlt(dc,0,0,width,height,source,r.L,r.T,w,h,Copy|IncludeLayered))
                throw new UserError("Display capture failed. No images sent.");
            SelectObject(dc,old); old=0;
            return Jpeg(bitmap,limit,false);
        } finally {
            if(old!=0) SelectObject(dc,old);
            if(bitmap!=0) DeleteObject(bitmap);
            if(dc!=0) DeleteDC(dc);
        }
    }
}
