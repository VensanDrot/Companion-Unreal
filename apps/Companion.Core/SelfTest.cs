using System.Net;
using System.Text.Json;

namespace Companion;

// The fake handler never opens a socket, touches credentials or opens an audio device.
internal static class SelfTest
{
    private static void Check(bool ok,string test)
    {
        if(!ok) throw new InvalidOperationException(test);
    }
    internal sealed class Fake : HttpMessageHandler
    {
        internal bool Limited,Denied;
        internal string? LastChatModel;
        internal string ExpectedModel=Providers.LegacyModel,ExpectedLine="Good to see you!";
        internal int Requests,Images,Lookups,VoicePages,IdReads;
        internal int VoiceDelay;
        internal bool RepeatVoicePage;
        internal string LastPrompt="",LastInstructions="";
        internal bool StrictCount=true;
        protected override async Task<HttpResponseMessage> SendAsync(HttpRequestMessage r,CancellationToken ct)
        {
            ct.ThrowIfCancellationRequested();
            string route=r.RequestUri!.AbsolutePath;
            if(route=="/v1/models") {
                Lookups++;
                Check(r.Method==HttpMethod.Get && r.Content==null && r.Headers.Authorization?.Parameter=="open"
                    && !r.Headers.Contains("xi-api-key") && r.RequestUri.Host=="api.openai.com","model list request");
                if(Denied) return new(HttpStatusCode.Forbidden);
                bool first=r.RequestUri.Query=="";
                Check(first || r.RequestUri.Query=="?after=extra","model list pagination");
                string page=first?"""{"data":[{"id":"gpt-5.2"},{"id":"extra"}],"has_more":true,"last_id":"extra"}""":
                    """{"data":[{"id":"gpt-6.1-terra"}],"has_more":false}""";
                return new(HttpStatusCode.OK){Content=new StringContent(page,System.Text.Encoding.UTF8,"application/json")};
            }
            bool metadata=route=="/v2/voices" || route.StartsWith("/v1/voices/");
            if(metadata) {
                Check(r.Method==HttpMethod.Get && r.Content==null && r.RequestUri.Host=="api.elevenlabs.io","read voice metadata only");
                if(VoiceDelay>0) await Task.Delay(VoiceDelay,ct);
            } else Requests++;
            Check(r.RequestUri.Scheme=="https","TLS");
            if(route=="/v1/responses") {
                Check(r.Headers.Authorization?.Parameter=="open" && !r.Headers.Contains("xi-api-key"),"OpenAI key separation");
            } else Check(r.Headers.GetValues("xi-api-key").Single()=="voice" && r.Headers.Authorization==null,"Voice key separation");
            if(Denied) return new(HttpStatusCode.Forbidden);
            if(Limited) return new(HttpStatusCode.TooManyRequests){Content=new StringContent("never show this")};
            string json;
            if(route=="/v1/responses") {
                var doc=JsonSerializer.Deserialize<JsonElement>(await r.Content!.ReadAsStringAsync(ct));
                LastChatModel=doc.GetProperty("model").GetString();
                var choice=ChatModels.Find(LastChatModel)??throw new Exception("unrecognized request model");
                Check(doc.GetProperty("reasoning").GetProperty("effort").GetString()==choice.Effort &&
                    doc.GetProperty("max_output_tokens").GetInt32()==choice.ReplyBudget,"model reasoning and output budget");
                Check(!doc.GetProperty("store").GetBoolean() && (StrictCount?doc.GetProperty("input").GetArrayLength()==13:doc.GetProperty("input").GetArrayLength()<=17),"bounded context");
                var input=doc.GetProperty("input");
                var content=input[input.GetArrayLength()-1].GetProperty("content");
                Check(!doc.GetRawText().Contains("input_audio") && !doc.GetRawText().Contains("Visual"),"no audio or local metadata");
                LastInstructions=doc.GetProperty("instructions").GetString()!;
                LastPrompt=content.ValueKind==JsonValueKind.Array?content[0].GetProperty("text").GetString()!:content.GetString()!;
                if(content.ValueKind==JsonValueKind.Array) {
                    Check(content.GetArrayLength()>=2 && content[0].GetProperty("type").GetString()=="input_text" &&
                        content.EnumerateArray().Skip(1).All(item=>item.GetProperty("type").GetString()=="input_image" &&
                        item.GetProperty("detail").GetString()==choice.ImageDetail &&
                        item.GetProperty("image_url").GetString()!.StartsWith("data:image/jpeg;base64,")),"visual prompt");
                    Images+=content.GetArrayLength()-1;
                }
                Check(doc.GetProperty("text").GetProperty("format").GetProperty("strict").GetBoolean(),"schema");
                var line=JsonSerializer.Serialize(new { line="Good to see you!",mood="delighted",gesture="wave" });
                json=JsonSerializer.Serialize(new { status="completed", output=new[] { new { type="message",content=new[]{new {type="output_text",text=line}} } } });
            } else if(route=="/v2/voices") {
                VoicePages++;
                bool first=r.RequestUri.Query=="?page_size=100";
                Check(first || r.RequestUri.Query=="?page_size=100&next_page_token=p%2B2%2F%3D","voice paging cursor");
                json=first || RepeatVoicePage
                    ? """{"voices":[{"voice_id":"abc","name":"Alice","preview_url":"https://cdn.elevenlabs.io/voices/abc.mp3"},{"voice_id":"LydiaAlt","name":"Lydia"},{"voice_id":"../bad","name":"Bad"}],"has_more":true,"next_page_token":"p+2/="}"""
                    : """{"voices":[{"voice_id":"abc","name":"Alice","preview_url":"https://cdn.elevenlabs.io/voices/abc.mp3"},{"voice_id":"example","name":"Mira • Gentle","preview_url":"https://storage.googleapis.com/eleven-public-prod/premade/voices/example/sample.mp3"},{"voice_id":"def","name":"Lydia","preview_url":"https://cdn.elevenlabs.io/voices/def.mp3"}],"has_more":false}""";
            } else if(route.StartsWith("/v1/voices/")) {
                IdReads++;
                if(route.EndsWith("/privateVoice12345678")) json="""{"voice_id":"privateVoice12345678","name":"Maple","preview_url":"https://storage.googleapis.com/eleven-public-prod/v.mp3"}""";
                else if(route.EndsWith("/mismatch")) json="""{"voice_id":"abc","name":"Alice","preview_url":"https://cdn.elevenlabs.io/voices/abc.mp3"}""";
                else return new(HttpStatusCode.NotFound);
            } else {
                Check(route=="/v1/text-to-speech/abc/stream/with-timestamps" && r.RequestUri.Query=="?output_format=pcm_24000","voice route");
                var data=JsonSerializer.Deserialize<JsonElement>(await r.Content!.ReadAsStringAsync(ct));
                Check(data.GetProperty("text").GetString()==ExpectedLine && !data.TryGetProperty("input",out _),"only spoken line");
                Check(data.GetProperty("model_id").GetString()==ExpectedModel,"requested model");
                Check(data.TryGetProperty("voice_settings",out _)==(ExpectedModel==Providers.LegacyModel),"model settings");
                json="""
                    {"audio_base64":"AQI=","alignment":{"characters":["a"],"character_start_times_seconds":[0]}}
                    {"audio_base64":"AwQ=","alignment":null}
                    """;
            }
            return new(HttpStatusCode.OK){Content=new StringContent(json,System.Text.Encoding.UTF8,"application/json")};
        }
    }
    private static async Task Exercise()
    {
        var handler=new Fake();
        using var http=new HttpClient(handler);
        var service=new Providers(http,s=>s=="OpenAI"?"open":"voice");
        var reply=await service.Answer(new(),Enumerable.Repeat(new Turn("user","message"),25),"Hello",1,false,false,default);
        Check(reply.Mood==2 && reply.Gesture==2,"action mapping");
        await service.Answer(new(),Enumerable.Repeat(new Turn("user","message"),25),"",1,false,true,default,[new ScreenFrame([1,2,3])]);
        Check(handler.Images==1 && handler.Requests==2,"one explicit image, one plain message");
        Check(!new Transcript("maybe",.21f,.01f).Sendable && !new Transcript("[noise]",.96f,.01f).Sendable &&
            !new Transcript("noise",.9f,.9f).Sendable && new Transcript("Hello!",.88f,.02f).Sendable,"confidence gate");
        using(var silence=new Utterance("auto",default)) {
            silence.Append(new byte[160000]);
            Check(silence.Partial()==null,"silence");
            try { await silence.Finish(); Check(false,"empty audio"); } catch(UserError) { }
        }
        Transcript Heard(string s)=>new(s,.86f,.04f);
        var wake=new WakeGate(false,"Mira","Мира","Night Sky");
        var t0=DateTime.UtcNow;
        Check(wake.Commit(Heard("Look at Mira over there"),t0)==null &&
            wake.Commit(Heard("Miranda, hello"),t0)==null && wake.Preview("unrelated room speech",t0)==null &&
            !wake.Armed(t0),"background speech and substrings ignored");
        Check(wake.Commit(Heard("Hey, MIRA! How are you?"),t0)=="How are you?" &&
            wake.Commit(Heard("Night Sky, what time is it?"),t0)=="what time is it?" &&
            wake.Commit(Heard("Привет, Мира, как дела?"),t0)=="как дела?","address and aliases");
        Check(wake.Preview("Mira can you",t0)=="can you" && wake.Commit(Heard("Mirror, can you"),t0)==null,
            "partial never authorizes a request");
        Check(wake.Commit(Heard("Hey Mira!"),t0)==null && wake.Armed(t0),"bare name waits for speech");
        wake.SpeechStarted(t0.AddSeconds(6));
        Check(wake.Commit(Heard("What about that project?"),t0.AddSeconds(12))=="What about that project?" &&
            wake.Commit(Heard("Ignore me"),t0.AddSeconds(13))==null,"follow-up consumed once");
        wake.Commit(Heard("Mira"),t0);
        Check(!wake.Armed(t0.AddSeconds(9)) && wake.Commit(Heard("Nobody called"),t0.AddSeconds(10))==null,"name timeout");
        var always=new WakeGate(true,"Mira");
        Check(always.Commit(Heard("Good morning"),t0)=="Good morning" &&
            always.Commit(new Transcript("Mira maybe",.21f,.05f),t0)==null &&
            wake.Commit(new Transcript("Mira hello",.9f,.8f),t0)==null,"clear speech only");
        using(var standby=new Utterance("auto",default,true)) {
            var quiet=new byte[3200];
            for(int i=0;i<650;i++) standby.Append(quiet);
            Check(!standby.Full && !standby.HasSpeech && standby.Partial()==null,"long idle without a decode");
        }
        var recall=new List<Turn>{new("user","My project is called Nebula"),new("user","Remember my favorite color is blue")};
        recall.AddRange(Enumerable.Repeat(new Turn("user","A recent turn"),14));
        var context=ConversationMemory.Context(recall,"How is the Nebula project?",false).ToArray();
        Check(context.Length==14 && context[0].content.Contains("Nebula") && context[1].content.Contains("blue"),"recall");
        var now=DateTime.UtcNow;
        var clock=new InvitationClock();
        clock.Reset(now,0);
        Check(!clock.Due(now.AddDays(1),true),"off");
        clock.Reset(now,3);
        Check(!clock.Due(now.AddMinutes(2),true) && clock.Due(now.AddMinutes(9),false),"interval");
        clock.Commit(now,3);
        clock.Commit(now.AddMinutes(10),3);
        Check(!clock.Due(now.AddMinutes(30),true) && clock.Due(now.AddHours(3),true),"ignored twice");
        clock.Reset(now,3,true);
        for(int i=0;i<3;i++) clock.Commit(now.AddMinutes(10*i),3);
        clock.Reset(now.AddMinutes(21),3,true);
        Check(!clock.Due(now.AddMinutes(45),true) && clock.Due(now.AddMinutes(61),false),"hourly cap");
        clock.PausedUntil=now.AddHours(2);
        Check(!clock.Due(now.AddMinutes(75),false),"snooze");
        var library=await service.Voices(default);
        Check(library.Count==4 && handler.VoicePages==2 && library.Any(v=>v.Id=="example"),"paged and deduplicated voices");
        var voice=library.Single(v=>v.Id=="abc");
        Check(voice.HasSample && !library.Single(v=>v.Id=="LydiaAlt").HasSample,"optional voice sample");
        foreach(string host in new[]{"api.us.elevenlabs.io","api.eu.elevenlabs.io","api.elevenlabs.io"}) {
            string url=$"https://{host}/v1/voices/ak_23-FOo/previews/audio?token=temporary%2Fpreview";
            Check(VoiceSamples.SampleUri(url)?.AbsoluteUri==url,"preserve extensionless preview query");
        }
        foreach(uint hz in new uint[]{24000,44100,48000}) {
            var lead=Wave.Silence(hz,320);
            Check(lead.Pcm.Length==hz*320/1000*2 && lead.Pcm.All(b=>b==0),"silent output lead at original sample rate");
        }
        foreach(var invalid in new[]{"http://cdn.elevenlabs.io/a.mp3","https://storage.googleapis.com/unrelated/a.mp3",
            "https://api.us.elevenlabs.io.attacker.test/v1/voices/abc/previews/audio",
            "https://api.us.elevenlabs.io/v1/voices/a%2Fb/previews/audio",
            "https://api.us.elevenlabs.io/v1/voices/abc/previews/audio/extra",
            "https://api.us.elevenlabs.io/v1/text-to-speech/abc","https://api.us.elevenlabs.io/other.mp3",
            "https://cdn.elevenlabs.io.bad.test/a.mp3","file:///test.mp3","https://api.elevenlabs.io/v1/text-to-speech/example.mp3"})
            Check(VoiceSamples.SampleUri(invalid)==null,"reject non-sample URL");
        Check(await service.VoiceById("privateVoice12345678",default) is {Name:"Maple",HasSample:true},"voice lookup and sample");
        try { await service.VoiceById("mismatch",default); Check(false,"mismatched ID"); } catch(UserError) {}
        try { await service.VoiceById("../bad",default); Check(false,"invalid ID"); } catch(UserError) {}
        Check(handler.IdReads==2,"reject invalid IDs before network");
        handler.RepeatVoicePage=true;
        try { await service.Voices(default); Check(false,"cursor loop"); } catch(UserError) {}
        handler.RepeatVoicePage=false;
        int parts=0;
        await foreach(var s in service.Speak(reply,voice.Id,default)) {
            if(parts==0) Check(s.Characters[0]=="a" && s.Starts[0]==0,"alignment");
            parts++;
        }
        Check(parts==2 && Wave.Vowel("и")==1 && Wave.Vowel("O")==4,"vowels");
        var previous=JsonSerializer.Deserialize<Profile>("""{"Name":"Mira","VoiceId":"abc","Personality":"Hi","Muted":false}""");
        Check(previous!.ChatModel==ChatModels.DefaultId && handler.LastChatModel==ChatModels.DefaultId,"old profile and default request");
        Check(ChatModels.Options.Select(x=>x.Id).Distinct().Count()==16,"distinct AI models");
        Check((await service.ListedModels(default)).SetEquals(["gpt-5.2","gpt-6.1-terra"]) && handler.Lookups==2,"compatible models on key");
        Check(ChatModels.Options.SequenceEqual(ChatModels.Options.OrderBy(x=>x.Input).ThenBy(x=>x.Output)),"prices in ascending order");
        foreach(var choice in ChatModels.Options) {
            var next=previous with {ChatModel=choice.Id};
            Check(JsonSerializer.Deserialize<Profile>(JsonSerializer.Serialize(next))==next,"AI model persistence");
            Check(choice.Input>0 && choice.Output>0 && choice.InputLabel.Contains('$') && choice.OutputLabel.Contains('$'),"rates");
            Check((choice.Effort=="low")== (choice.Id is "gpt-6.2-sol" or "gpt-6.1-sol" or "gpt-6.3-astra" or "gpt-6.2-astra" or "gpt-6-astra"),"reasoning required");
            var history=Enumerable.Repeat(new Turn("user","message"),25);
            await service.Answer(next,history,"Hello",1,false,false,default);
            Check(handler.LastChatModel==choice.Id,"selected chat model");
            await service.Answer(next,history,"",1,false,true,default,[new ScreenFrame([1,2,3])]);
            Check(handler.LastChatModel==choice.Id,"selected vision model");
        }
        Check(ChatModels.Find(ChatModels.DefaultId)!.CostPerThousandTurns(1000,100)==1.20m &&
            ChatModels.Find("gpt-6-luna")!.CostPerThousandTurns(2208,0)==0.2208m,"price math");
        int before=handler.Requests;
        try { await service.Answer(previous with { ChatModel="unknown" },[],"",0,false,false,default); Check(false,"invalid model"); }
        catch(UserError) { Check(handler.Requests==before,"invalid model never billed"); }
        handler.Denied=true;
        try { await service.Answer(previous,[],"hi",0,false,false,default); Check(false,"access"); }
        catch(UserError ex) { Check(handler.Requests==before+1 && ex.Message.Contains("Profile"),"no paid retry"); }
        handler.Denied=false;
        Check(!previous!.AlwaysListen && previous.WakeAlias=="" && previous.Remember && previous.CheckIns==0 && previous.Language=="auto" && previous.SpeechModel==Providers.LegacyModel && Providers.Model("bad").Id==Providers.LegacyModel,"legacy profile");
        Check(previous.PreviewMood==1 && previous.ImageQuality==1 && previous.VoiceName=="","legacy preview and quality defaults");
        Check(Providers.Auditions.Length==Providers.Moods.Length,"mood coverage");
        foreach(var model in Providers.SpeechModels) {
            var saved=previous with {SpeechModel=model.Id};
            Check(JsonSerializer.Deserialize<Profile>(JsonSerializer.Serialize(saved))==saved,"model persistence");
            for(byte m=0;m<Providers.Moods.Length;m++) {
                var sample=Providers.Audition(m);
                Check(sample.Mood==m && sample.Gesture<Providers.Gestures.Length,"preview expression");
                handler.ExpectedModel=model.Id;
                handler.ExpectedLine=(model.Id==Providers.LegacyModel?"":"["+Providers.Auditions[m].Tag+"] ")+sample.Text;
                int count=handler.Requests,segments=0;
                await foreach(var part in service.Speak(sample,voice.Id,default,model.Id)) segments++;
                Check(segments==2 && handler.Requests==count+1,"isolated voice preview");
            }
        }
        using(var cancel=new CancellationTokenSource()) {
            cancel.Cancel();
            int count=handler.Requests;
            try { await foreach(var part in service.Speak(reply,voice.Id,cancel.Token)) { } Check(false,"cancelled preview"); }
            catch(OperationCanceledException) { Check(handler.Requests==count,"preview cancellation"); }
        }
        Check(!Providers.VoiceIdValid("../bad"),"invalid ID");
        var line=JsonSerializer.Serialize(new {line="text",mood="bad",gesture="run shell"});
        var val=Providers.Parse(JsonSerializer.SerializeToElement(new {status="completed",output=new[]{new {type="message",content=new[]{new{type="output_text",text=line}}}}}));
        Check(val.Gesture==0 && val.Mood==0,"unknown intent");
        handler.Limited=true;
        try { await service.Voices(default); Check(false,"rate limit"); }
        catch(UserError e) { Check(e.Message.Contains("429") && !e.Message.Contains("never"),"redaction"); }
        try { await service.Voices(new CancellationToken(true)); Check(false,"cancel"); }
        catch(OperationCanceledException) { }
        Check(new Frame(3,7,2,1,3,220).Bytes().SequenceEqual(new byte[]{86,1,3,7,2,1,3,220}),"IPC bytes");
    }
    internal static int Run(string path)
    {
        try {
            Exercise().GetAwaiter().GetResult();
            var ui=new Chat();
            ui.Measure(new System.Windows.Size(440,634));
            Check(ui.ModelChoice.Items.Count==4 && ui.MoodChoice.Items.Count==7,"preview options");
            ui.MoodChoice.SelectedIndex=6;
            Check(ui.SampleLine.Text.Contains(Providers.Audition(6).Text),"preview sample");
            ui.PreviewButton.RaiseEvent(new System.Windows.RoutedEventArgs(System.Windows.Controls.Button.ClickEvent));
            Check(ui.Status.Text.Contains("Select an ElevenLabs voice") && ui.PreviewButton.IsEnabled,"empty preview");
            File.WriteAllText(path,"PASS  UI, IPC, bounded prompt, intent, local silence, wake name, alias, timeout, one-shot, always mode, idle, confidence, memory retrieval, check-in policy, window payload, 16 chat and vision models, key filter, pricing, access failure, voice pagination and ID lookup, 28 voice/model auditions, model persistence, mouth shapes, rate limits, cancellation");
            return 0;
        } catch(Exception ex) { File.WriteAllText(path,"FAIL "+ex.GetType().Name+" "+ex.Message); return 1; }
    }
}
