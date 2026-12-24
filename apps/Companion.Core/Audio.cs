using System.IO;
using System.Runtime.InteropServices;

namespace Companion;

// All WinMM access runs on the window dispatcher. Buffers remain pinned
// until the driver returns the header on completion or reset.
internal interface IAudioFeed : IDisposable
{
    void Pump(Utterance target);
}

internal sealed class Wave : IAudioFeed
{
    [StructLayout(LayoutKind.Sequential,Pack=2)]
    private struct Format
    {
        public ushort Tag,Channels;
        public uint Samples,Bytes;
        public ushort Align,Bits,Extra;
    }
    [StructLayout(LayoutKind.Sequential)]
    private struct Header
    {
        public IntPtr Data;
        public uint Length,Recorded;
        public UIntPtr User;
        public uint Flags,Loops;
        public IntPtr Next,Reserved;
    }
    [StructLayout(LayoutKind.Sequential)]
    private struct Position { public uint Type,Value,Unused; }
    const string Win="winmm.dll";
    [DllImport(Win)] static extern int waveInOpen(out IntPtr h,uint device,ref Format fmt,IntPtr cb,IntPtr user,uint flags);
    [DllImport(Win)] static extern int waveInPrepareHeader(IntPtr h,IntPtr p,int n);
    [DllImport(Win)] static extern int waveInAddBuffer(IntPtr h,IntPtr p,int n);
    [DllImport(Win)] static extern int waveInStart(IntPtr h);
    [DllImport(Win)] static extern int waveInReset(IntPtr h);
    [DllImport(Win)] static extern int waveInUnprepareHeader(IntPtr h,IntPtr p,int n);
    [DllImport(Win)] static extern int waveInClose(IntPtr h);
    [DllImport(Win)] static extern int waveOutOpen(out IntPtr h,uint device,ref Format fmt,IntPtr cb,IntPtr user,uint flags);
    [DllImport(Win)] static extern int waveOutPrepareHeader(IntPtr h,IntPtr p,int n);
    [DllImport(Win)] static extern int waveOutWrite(IntPtr h,IntPtr p,int n);
    [DllImport(Win)] static extern int waveOutGetPosition(IntPtr h,ref Position pos,int n);
    [DllImport(Win)] static extern int waveOutReset(IntPtr h);
    [DllImport(Win)] static extern int waveOutUnprepareHeader(IntPtr h,IntPtr p,int n);
    [DllImport(Win)] static extern int waveOutClose(IntPtr h);
    private static readonly int Size=Marshal.SizeOf<Header>();
    private readonly List<(IntPtr Address,GCHandle Pin,Segment Data,int Offset)> parts=[];
    private IntPtr handle;
    private readonly bool input;
    private readonly uint rate;
    private readonly int leadBytes;
    private int queued;
    internal bool Done=>parts.Count>0 && (Marshal.PtrToStructure<Header>(parts[^1].Address).Flags&1)!=0;
    private void Require(int result)
    {
        if(result!=0) throw new UserError(input?"Microphone unavailable. Check Windows permissions and the default input.":"Cannot play speech. Check the default output in Windows.");
    }
    // Open the output with quiet frames so a sleeping device has time to
    // wake before the first consonant. Queue them once, never between chunks.
    internal static Segment Silence(uint rate,int ms)=>new(new byte[(int)(rate*ms/1000)*2],[],[]);
    public Wave(bool capture=false,bool continuous=false,uint outputRate=24000,bool preview=false)
    {
        input=capture;
        rate=input?16000u:outputRate;
        var fmt=new Format{Tag=1,Channels=1,Samples=rate,Bytes=rate*2,Align=2,Bits=16};
        try {
            if(!input) {
                Require(waveOutOpen(out handle,uint.MaxValue,ref fmt,0,0,0));
                Enqueue(Silence(rate,preview?320:160));
                leadBytes=queued;
                return;
            }
            Require(waveInOpen(out handle,uint.MaxValue,ref fmt,0,0,0));
            // Queue short input buffers up front so recognition can start during capture.
            for(int i=0;i<(continuous?32:300);i++) Enqueue(new(new byte[3200],[],[]));
            Require(waveInStart(handle));
        } catch { Dispose(); throw; }
    }
    internal void Enqueue(Segment data)
    {
        if(handle==0) throw new ObjectDisposedException(nameof(Wave));
        var addr=Marshal.AllocHGlobal(Size);
        var pin=GCHandle.Alloc(data.Pcm,GCHandleType.Pinned);
        var h=new Header { Data=pin.AddrOfPinnedObject(),Length=(uint)data.Pcm.Length };
        Marshal.StructureToPtr(h,addr,false);
        parts.Add((addr,pin,data,queued));
        if(input) {
            Require(waveInPrepareHeader(handle,addr,Size));
            Require(waveInAddBuffer(handle,addr,Size));
        } else {
            Require(waveOutPrepareHeader(handle,addr,Size));
            Require(waveOutWrite(handle,addr,Size));
        }
        queued+=data.Pcm.Length;
    }
    // Allow buffered audio to drain before releasing the device. Explicit
    // cancellation still resets it immediately.
    internal void FinishOutput()=>Enqueue(Silence(rate,100));
    private int consumed;
    // Continuous mode recycles prepared 100 ms buffers. Stop at an endpoint
    // so the next utterance can start while the previous one finishes decoding.
    public void Pump(Utterance target)
    {
        if(!input || handle==0) throw new InvalidOperationException();
        for(int n=0;n<parts.Count && !target.Paused && !target.Full;n++) {
            var part=parts[consumed];
            var header=Marshal.PtrToStructure<Header>(part.Address);
            if((header.Flags&1)==0) break;
            target.Append(part.Data.Pcm.AsSpan(0,(int)header.Recorded&~1));
            Array.Clear(part.Data.Pcm);
            header.Recorded=0;
            header.Flags&=~1u;
            Marshal.StructureToPtr(header,part.Address,false);
            Require(waveInAddBuffer(handle,part.Address,Size));
            consumed=(consumed+1)%parts.Count;
        }
    }
    internal void Drain(Utterance target,bool finish=false)
    {
        if(!input || handle==0) throw new InvalidOperationException();
        if(finish) Require(waveInReset(handle));
        while(consumed<parts.Count) {
            var part=parts[consumed];
            var header=Marshal.PtrToStructure<Header>(part.Address);
            if((header.Flags&1)==0) break;
            target.Append(part.Data.Pcm.AsSpan(0,(int)header.Recorded&~1));
            Array.Clear(part.Data.Pcm);
            consumed++;
        }
    }
    internal static byte Vowel(string letter)=>letter.ToLowerInvariant() switch {
        "i" or "y" or "и" or "ы" or "і" or "í" or "い"=>1,
        "u" or "у" or "ю" or "ü" or "ú" or "う"=>2,
        "e" or "е" or "э" or "é" or "え"=>3,
        "o" or "о" or "ё" or "ó" or "お"=>4,
        "p" or "b" or "m" or "м" or "б" or "п"=>5,
        _=>0
    };
    internal (byte vowel,byte level) Mouth()
    {
        var pos=new Position {Type=4};
        if(input || handle==0 || waveOutGetPosition(handle,ref pos,Marshal.SizeOf<Position>())!=0) return (0,0);
        int place=pos.Type switch {4=>(int)pos.Value,2=>(int)pos.Value*2,1=>(int)(pos.Value*(long)rate/1000)*2,_=>0};
        foreach(var part in parts) {
            var s=part.Data;
            int i=(place-part.Offset)&~1;
            if(i<0 || i>=s.Pcm.Length) continue;
            double power=0;
            int end=Math.Min(i+1152,s.Pcm.Length);
            for(int j=i;j<end;j+=2) { double x=BitConverter.ToInt16(s.Pcm,j); power+=x*x; }
            double volume=Math.Clamp((Math.Sqrt(power*2/(end-i))-100)/3900,0,1);
            byte shape=0;
            if(s.Starts.Length>0 && s.Starts.Length==s.Characters.Length) {
                double t=i/(2.0*rate);
                if(s.Starts[0]>=(part.Offset-leadBytes)/(2.0*rate)-.005) t=(place-leadBytes)/(2.0*rate);
                int k=Array.BinarySearch(s.Starts,t);
                if(k<0) k=~k-1;
                if(k>=0) shape=Vowel(s.Characters[k]);
            }
            return shape==5?((byte)0,(byte)0):(shape,(byte)(Math.Sqrt(volume)*222));
        }
        return (0,0);
    }
    public void Dispose()
    {
        if(handle==0) return;
        if(input) waveInReset(handle); else if(!Done) waveOutReset(handle);
        foreach(var p in parts) {
            if(input) waveInUnprepareHeader(handle,p.Address,Size);
            else waveOutUnprepareHeader(handle,p.Address,Size);
            p.Pin.Free();
            Marshal.FreeHGlobal(p.Address);
            if(input) Array.Clear(p.Data.Pcm);
        }
        if(input) waveInClose(handle); else waveOutClose(handle);
        handle=0;
        parts.Clear();
    }
}
