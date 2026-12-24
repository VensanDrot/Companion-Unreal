using System.Diagnostics;
using System.Security.Cryptography;
using System.Text;
using Whisper.net;

namespace Companion;

internal readonly record struct Transcript(string Text,float Confidence,float Silence)
{
    internal bool Sendable=>Text is { Length: >0 and <=1800 } && Text.Any(char.IsLetterOrDigit)
        && Confidence>=.55f && Silence<.55f && !Text.StartsWith('[') && !Text.StartsWith('(')
        && !Text.Contains('♪');
}

// One CPU model for this worker. No network fallback, microphone files or decoder
// history shared between utterances. Only completed WinMM buffers reach the decoder.
internal static class LocalSpeech
{
    internal static readonly string Model=Path.GetFullPath(Path.Combine(AppContext.BaseDirectory,
        File.Exists(Path.Combine(AppContext.BaseDirectory,"whisper","ggml-base.bin"))
            ? "whisper/ggml-base.bin" : "../../local/whisper/ggml-base.bin"));
    private static readonly SemaphoreSlim Gate=new(1);
    private static WhisperFactory? factory;
    private static WhisperFactory Load()
    {
        if(factory!=null) return factory;
        if(!File.Exists(Model)) throw new UserError("Run setup-whisper.ps1 once to install local speech.");
        using var stream=File.OpenRead(Model);
        if(Convert.ToHexStringLower(SHA256.HashData(stream))!="60ed5bc3dd14eea856493d334349b405782ddcaf0028d4b5df4088345fba2efe")
            throw new UserError("Speech model damaged. Run setup-whisper.ps1 again.");
        return factory=WhisperFactory.FromPath(Model);
    }
    internal static async Task Warm()
    {
        await Gate.WaitAsync().ConfigureAwait(false);
        try { await Task.Run(Load).ConfigureAwait(false); }
        catch { /* Show setup instructions on the first actual mic request. */ }
        finally { Gate.Release(); }
    }
    internal static async Task<Transcript> Decode(float[] pcm,string language,CancellationToken token)
    {
        try {
            await Gate.WaitAsync(token);
            try {
                token.ThrowIfCancellationRequested();
                await using var processor=Load().CreateBuilder().WithLanguage(language).WithNoContext()
                    .WithAudioContextSize(Math.Clamp(pcm.Length/320+100,384,1500))
                    .WithThreads(Math.Clamp(Environment.ProcessorCount/2,1,6))
                    .WithTemperature(0).WithTemperatureInc(0).WithProbabilities().Build();
                var words=new StringBuilder();
                float confidence=1,silence=0;
                await foreach(var piece in processor.ProcessAsync(pcm,token)) {
                    if(string.IsNullOrWhiteSpace(piece.Text)) continue;
                    words.Append(piece.Text);
                    confidence=Math.Min(confidence,piece.Probability);
                    silence=Math.Max(silence,piece.NoSpeechProbability);
                }
                token.ThrowIfCancellationRequested();
                return new(words.ToString().Trim(),confidence,silence);
            } finally { Gate.Release(); }
        } finally { Array.Clear(pcm); }
    }
}

// Re-decode the current utterance while speaking. Coalesce new buffers during
// inference and reuse a settled result if only trailing silence was received.
internal sealed class Utterance(string language,CancellationToken token,bool continuous=false) : IDisposable
{
    private const int Rate=16000, Frame=320;
    private readonly float[] samples=new float[Rate*30];
    private int size,frames,lastVoice,voiceFrames,decodedThrough;
    private Task<Transcript>? pending;
    internal bool HasSpeech=>voiceFrames>=9;
    internal bool Paused=>HasSpeech && size-lastVoice>=Rate;
    internal bool Full=>size==samples.Length;
    internal void Append(ReadOnlySpan<byte> bytes)
    {
        var input=System.Runtime.InteropServices.MemoryMarshal.Cast<byte,short>(bytes);
        foreach(short s in input) {
            if(Full) break;
            samples[size++]=s/32768f;
        }
        while(frames+Frame<=size) {
            double power=0;
            for(int i=frames;i<frames+Frame;i++) power+=samples[i]*samples[i];
            frames+=Frame;
            if(power/Frame>.00005) { lastVoice=frames; voiceFrames++; }
        }
        // Keep just a short lead-in while waiting. A click or other brief noise
        // cannot accumulate across minutes and trigger recognition by itself.
        if(continuous && !HasSpeech && size-lastVoice>=Rate/2) {
            const int lead=Rate/5;
            Array.Copy(samples,size-lead,samples,0,lead);
            Array.Clear(samples,lead,size-lead);
            size=frames=lead;
            lastVoice=voiceFrames=0;
        }
    }
    internal Task<Transcript>? Partial()
    {
        if(voiceFrames<9 || size<Rate*.65 || pending is { IsCompleted:false }) return null;
        if(lastVoice<=decodedThrough || (decodedThrough>0 && size-decodedThrough<Rate*.8 && size-lastVoice<Rate*.35)) return null;
        return Start();
    }
    private Task<Transcript> Start()
    {
        decodedThrough=size;
        var copy=new float[Math.Max(Rate,size)];
        Array.Copy(samples,copy,size);
        return pending=Task.Run(()=>LocalSpeech.Decode(copy,language,token));
    }
    internal async Task<Transcript> Finish()
    {
        if(voiceFrames<9) throw new UserError("I didn't hear speech. Hold the mic while you talk.");
        if(pending!=null) {
            var result=await pending;
            token.ThrowIfCancellationRequested();
            if(lastVoice<=decodedThrough && result.Sendable) return result;
        }
        token.ThrowIfCancellationRequested();
        return await Start();
    }
    public void Dispose()=>Array.Clear(samples);
}

internal static class SpeechCheck
{
    internal static async Task Run(string fixture,string output)
    {
        File.WriteAllText(output,"");
        var wav=File.ReadAllBytes(fixture);
        int begin=wav.AsSpan().IndexOf("data"u8)+8;
        if(begin<8 || BitConverter.ToInt32(wav,24)!=16000 || BitConverter.ToInt16(wav,22)!=1) throw new InvalidDataException();
        using var input=new Utterance("auto",default);
        var watch=Stopwatch.StartNew();
        await LocalSpeech.Warm();
        var results=new List<string>{$"Warm {watch.ElapsedMilliseconds}ms"};
        int count=0;
        for(int i=begin;i<wav.Length;i+=64000) {
            input.Append(wav.AsSpan(i,Math.Min(64000,wav.Length-i)));
            watch.Restart();
            if(input.Partial() is { } task) {
                var part=await task;
                if(part.Text.Length>0) count++;
                results.Add($"Partial {watch.ElapsedMilliseconds}ms {part.Confidence:F2} / {part.Silence:F2} ({part.Text.Length} chars)");
            }
        }
        input.Append(new byte[32000]);
        watch.Restart();
        var final=await input.Finish();
        results.Add($"Endpoint {watch.ElapsedMilliseconds}ms {final.Confidence:F2} / {final.Silence:F2} ({final.Text.Length} chars)");
        bool ok=count>=2 && input.Paused && final.Sendable && final.Text.Contains("country",StringComparison.OrdinalIgnoreCase);
        // Interrupt an in-flight decode and verify no stale result escapes into a later turn.
        using var stop=new CancellationTokenSource();
        using var interrupted=new Utterance("en",stop.Token);
        interrupted.Append(wav.AsSpan(begin,64000));
        var pending=interrupted.Partial()??throw new InvalidDataException();
        await Task.Delay(50);
        stop.Cancel();
        try { await pending; ok=false; }
        catch(OperationCanceledException) { results.Add("PASS interruption"); }
        using var next=new Utterance("en",default);
        next.Append(wav.AsSpan(begin,64000));
        var first=next.Partial()??throw new InvalidDataException();
        next.Append(wav.AsSpan(begin+64000,128000));
        var full=await next.Finish();
        if(full.Text.Length>(await first).Text.Length && full.Sendable) results.Add("PASS release during partial, fresh tail decoded");
        else ok=false;
        results.Add(ok?"PASS offline speech":"FAIL offline speech");
        File.WriteAllLines(output,results);
        if(!ok) throw new InvalidDataException("Speech fixture failed.");
    }
}
