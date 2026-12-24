using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Interop;

namespace Companion;

public partial class Chat
{
    [DllImport("user32.dll")] private static extern bool SetWindowDisplayAffinity(IntPtr window,uint affinity);
    private async Task<ScreenFrame[]> CaptureForTurn(WindowShare target,bool automatic,CancellationToken token)
    {
        int limit=ScreenLimit;
        if(!target.AllScreens || !IsVisible || WindowState==WindowState.Minimized)
            return await target.Capture(automatic,token,t=>desktopCapture(limit,t));

        // Exclude only this app's chat window during the snapshot, so typing
        // a question doesn't minimize Chat, expose its history or steal focus.
        const uint ExcludeFromCapture=0x11;
        var handle=new WindowInteropHelper(this).Handle;
        if(!SetWindowDisplayAffinity(handle,ExcludeFromCapture))
            throw new UserError("Could not exclude Companion. Close Chat and try again.");
        try {
            await Task.Delay(45,token);
            return await target.Capture(automatic,token,t=>desktopCapture(limit,t));
        } finally {
            SetWindowDisplayAffinity(handle,0);
        }
    }
}
