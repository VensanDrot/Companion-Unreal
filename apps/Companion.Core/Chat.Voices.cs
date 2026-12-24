using System.Windows;

namespace Companion;

public partial class Chat
{
    // Catalog reads never take ownership of a chat turn or start a voice preview.
    private CancellationTokenSource? listingVoices,lookingUpVoice;
    private bool voiceListRequested;
    private string? listError,lookupError;
    private bool VoiceKeyPresent=>hasVoice || El.Password.Trim().Length>0;

    private void StopVoiceLookup()
    {
        var old=lookingUpVoice;
        lookingUpVoice=null;
        old?.Cancel();
        lookupError=null;
    }
    private void ResetVoices()
    {
        var old=listingVoices;
        listingVoices=null;
        old?.Cancel();
        StopVoiceLookup();
        voiceListRequested=false;
        listError=null;
        Options.IsDropDownOpen=false;
        Options.ItemsSource=null;
        SyncVoice();
    }
    private string voiceId="";
    private void PickVoice(object? sender,EventArgs e)
    {
        if(Options.SelectedItem is Voice voice) SetVoiceId(voice.Id);
    }
    private void SetVoiceId(string id)
    {
        id=id.Trim();
        if(id==voiceId) return;
        if(previewing) Cancel();
        StopVoiceLookup();
        voiceId=id;
        SyncVoice();
        SavePreferences();
        if(voiceListRequested && id.Length>0 && listError==null) _=ResolveVoice();
    }
    private void SyncVoice()
    {
        string id=voiceId;
        var selected=Options.Items.OfType<Voice>().FirstOrDefault(v=>v.Id==id);
        Options.SelectedItem=selected;
        int count=Options.Items.Count;
        bool loading=listingVoices!=null;
        Options.IsEnabled=VoiceKeyPresent && (count>0 || !loading);
        LoadVoices.IsEnabled=VoiceKeyPresent && !loading;
        Options.PlaceholderText=id.Length>0 && id==profile.VoiceId && profile.VoiceName.Length>0?profile.VoiceName:
            loading?"Loading voices…":lookingUpVoice!=null?"Looking up voice…":
            id.Length>0?"Custom voice":"Choose a voice";
        VoiceStatus.Text=!VoiceKeyPresent?"Add an ElevenLabs key in Keys to load voices.":
            loading?"Getting voices from ElevenLabs…":
            lookingUpVoice!=null?"Checking this ID with ElevenLabs…":
            lookupError??listError??(
            count==0?"No voices listed. Open the picker to paste a voice ID.":
            $"{count} {(count==1?"voice":"voices")}  ·  {Options.Items.OfType<Voice>().Count(v=>v.HasSample)} free previews");
    }
    private void OnVoices(object sender,RoutedEventArgs e)=>_=LoadVoiceList();

    private async Task LoadVoiceList()
    {
        if(listingVoices!=null) return;
        if(!VoiceKeyPresent) { SyncVoice(); return; }
        StopVoiceLookup();
        using var op=new CancellationTokenSource(TimeSpan.FromSeconds(25));
        listingVoices=op;
        listError=null;
        voiceListRequested=true;
        SyncVoice();
        try {
            var voices=await DraftVoiceProvider().Voices(op.Token);
            op.Token.ThrowIfCancellationRequested();
            if(listingVoices!=op) return;
            Options.ItemsSource=voices;
        } catch(Exception ex) {
            if(listingVoices!=op) return;
            listError=Error(ex);
        } finally {
            if(listingVoices==op) {
                listingVoices=null;
                SyncVoice();
            }
        }
        // A different ID may have been selected while pages arrived.
        if(listError==null && Options.SelectedItem==null && Providers.VoiceIdValid(voiceId))
            await ResolveVoice();
    }
    private async Task ResolveVoice()
    {
        if(!settings || !VoiceKeyPresent || listingVoices!=null || Options.SelectedItem!=null) return;
        StopVoiceLookup();
        string id=voiceId;
        if(!Providers.VoiceIdValid(id)) {
            lookupError="Enter a valid ElevenLabs voice ID.";
            SyncVoice();
            return;
        }
        using var op=new CancellationTokenSource(TimeSpan.FromSeconds(12));
        lookingUpVoice=op;
        SyncVoice();
        try {
            var match=await DraftVoiceProvider().VoiceById(id,op.Token);
            op.Token.ThrowIfCancellationRequested();
            if(lookingUpVoice!=op || voiceId!=id) return;
            Options.ItemsSource=Options.Items.OfType<Voice>().Prepend(match).ToArray();
        } catch(Exception ex) {
            if(lookingUpVoice==op) lookupError="Could not load the voice name. "+Error(ex);
        } finally {
            if(lookingUpVoice==op) {
                lookingUpVoice=null;
                SyncVoice();
                if(Options.SelectedItem!=null) SavePreferences();
            }
        }
    }
}
