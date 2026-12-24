using System.IO;
using System.Net.Http;
using NLayer;

namespace Companion;

// Play only provider-supplied clips. This client has no access to API keys,
// cookies or the synthesis endpoint. No files are created on the user's PC.
internal static class VoiceSamples
{
    private static readonly HttpClient PublicAudio=new(new HttpClientHandler {
        AllowAutoRedirect=false,UseCookies=false
    }) { Timeout=TimeSpan.FromSeconds(12),MaxResponseContentBufferSize=4_000_000 };

    internal static Uri? SampleUri(string? value)
    {
        if(!Uri.TryCreate(value,UriKind.Absolute,out var uri) || uri.Scheme!=Uri.UriSchemeHttps ||
           !uri.IsDefaultPort || uri.UserInfo.Length!=0)
            return null;
        // Regional preview URLs carry a query and have no file extension.
        // Accept only the read-only recording route on those API hosts.
        if(uri.Host is "api.elevenlabs.io" or "api.us.elevenlabs.io" or "api.eu.elevenlabs.io")
            return uri.AbsolutePath.Split('/') is ["","v1","voices",var id,"previews","audio"] &&
                Providers.VoiceIdValid(id) ? uri : null;
        if(!uri.AbsolutePath.EndsWith(".mp3",StringComparison.OrdinalIgnoreCase)) return null;
        return uri.Host switch {
            "storage.googleapis.com" when uri.AbsolutePath.StartsWith("/eleven-public-prod/",StringComparison.Ordinal)=>uri,
            "eleven-public-prod.storage.googleapis.com" or "cdn.elevenlabs.io" or "storage.elevenlabs.io"=>uri,
            _=>null
        };
    }

    internal static async Task<(byte[] pcm,uint rate)> Load(Uri uri,CancellationToken token)
    {
        if(SampleUri(uri.AbsoluteUri)==null) throw new UserError("No sample available.");
        var file=await PublicAudio.GetByteArrayAsync(uri,token);
        return await Task.Run(()=>Decode(file,token),token);
    }

    // WinMM expects signed 16-bit mono. Preserve the source sample rate and
    // bound decoded audio even for an unexpectedly long or malformed file.
    internal static (byte[] pcm,uint rate) Decode(byte[] file,CancellationToken token)
    {
        using var input=new MemoryStream(file,false);
        using var decoder=new MpegFile(input);
        int channels=decoder.Channels,rate=decoder.SampleRate;
        if(channels is <1 or >2 || rate is <8000 or >48000) throw new InvalidDataException();
        var buffer=new float[8192];
        using var pcm=new MemoryStream();
        using var writer=new BinaryWriter(pcm);
        while(pcm.Length<rate*2*60) {
            token.ThrowIfCancellationRequested();
            int count=decoder.ReadSamples(buffer,0,buffer.Length);
            if(count==0) break;
            for(int i=0;i+channels<=count;i+=channels) {
                float sample=channels==1?buffer[i]:(buffer[i]+buffer[i+1])*0.5f;
                writer.Write((short)(Math.Clamp(sample,-1f,1f)*short.MaxValue));
            }
        }
        if(pcm.Length==0) throw new InvalidDataException();
        return (pcm.ToArray(),(uint)rate);
    }

    internal static async Task Play(Uri uri,Action started,CancellationToken token)
    {
        var (pcm,rate)=await Load(uri,token);
        token.ThrowIfCancellationRequested();
        using var wave=new Wave(outputRate:rate,preview:true);
        wave.Enqueue(new Segment(pcm,[],[]));
        wave.FinishOutput();
        // The picker cancels on its dispatcher. Reset the output immediately
        // before another row can begin, even while the delay is pending.
        using var stop=token.Register(wave.Dispose);
        started();
        while(!token.IsCancellationRequested && !wave.Done) await Task.Delay(24,token);
    }
}
