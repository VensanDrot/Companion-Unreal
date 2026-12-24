using System.Windows;
using System.Windows.Threading;

namespace Companion;

public partial class Chat
{
    private bool loadingPreferences;
    private string? preferenceError;
    private readonly DispatcherTimer textSave=new(){Interval=TimeSpan.FromMilliseconds(450)};
    private string PreferenceStatus=>preferenceError ??
        (account==null?"Local storage unavailable. Changes cannot be saved.":
        Ai.Password.Length>0 || El.Password.Length>0?"Save and chat to store new API keys.":
        textSave.IsEnabled?"Saving changes…":
        ScreensTab.IsChecked==true?"Image detail saves automatically. Sharing lasts for this session.":
        "Settings save automatically on this PC.");

    private void WatchPreferences()
    {
        ChatModelChoice.SelectionChanged+=(_,_)=>SavePreferences();
        LanguageChoice.SelectionChanged+=(_,_)=>SavePreferences();
        foreach(var choice in new[]{Frequency,SendChoice,ModelChoice,MoodChoice,ScreenQuality})
            choice.SelectionChanged+=(_,_)=>SavePreferences();
        foreach(var toggle in new[]{Muted,SaveReactions})
            toggle.Click+=(_,_)=>SavePreferences();
        Remember.Click+=MemoryClicked;
        foreach(var field in new[]{Nickname,Persona,WakeName}) {
            field.TextChanged+=(_,_)=>{
                if(!settings || loadingPreferences) return;
                textSave.Stop();
                textSave.Start();
                Status.Text=PreferenceStatus;
            };
            field.LostKeyboardFocus+=(_,_)=>FlushText();
        }
        textSave.Tick+=(_,_)=>FlushText();
        foreach(var key in new[]{Ai,El})
            key.PasswordChanged+=(_,_)=>{if(settings && !loadingPreferences) Status.Text=PreferenceStatus;};
    }
    private void FlushText()
    {
        if(!textSave.IsEnabled) return;
        textSave.Stop();
        SavePreferences();
    }
    // Keep mic and screen consent out of the profile. Keys use Credential
    // Manager only on explicit save. Catalog refreshes never clear the ID.
    private Profile ReadPreferences()
    {
        string name=Nickname.Text.Trim();
        string display=Options.SelectedItem is Voice v && v.Id==voiceId?v.Name:
            profile.VoiceId==voiceId?profile.VoiceName:"";
        return profile with {
            Name=new WakeGate(false,name).HasName?name:profile.Name,
            Personality=Persona.Text.Trim(), WakeAlias=WakeName.Text.Trim(),
            VoiceId=voiceId, VoiceName=display, SpeechModel=SelectedModel.Id,
            ChatModel=(ChatModelChoice.SelectedItem as ChatModelOption)?.Id??profile.ChatModel,
            PreviewMood=MoodChoice.SelectedIndex, Muted=Muted.IsChecked==true,
            CheckIns=Frequency.SelectedIndex, PausedUntil=clock.PausedUntil,
            Dictation=SendChoice.SelectedIndex, Language=Languages[LanguageChoice.SelectedIndex],
            ImageQuality=ScreenQuality.SelectedIndex,
            SaveReactions=profile.Remember && SaveReactions.IsChecked==true
        };
    }
    private void SavePreferences()
    {
        if(!settings || loadingPreferences || account==null) return;
        try {
            var next=ReadPreferences();
            bool reschedule=next.CheckIns!=profile.CheckIns;
            if(next!=profile) SaveProfile(next);
            if(reschedule) clock.Reset(DateTime.UtcNow,next.CheckIns);
            Sub.Text=profile.Name;
            preferenceError=new WakeGate(false,Nickname.Text.Trim()).HasName?null:"Enter a name you can say aloud.";
        } catch(Exception error) { preferenceError=Error(error); }
        if(operation==null) Status.Text=PreferenceStatus;
    }
    private void MemoryClicked(object sender,RoutedEventArgs e)
    {
        bool remember=Remember.IsChecked==true;
        if(!remember && MessageBox.Show(this,"Turning off memory deletes the entire saved conversation across all models. Continue?",
            "Companion",MessageBoxButton.YesNo,MessageBoxImage.Warning,MessageBoxResult.No)!=MessageBoxResult.Yes) {
            Remember.IsChecked=profile.Remember;
            return;
        }
        try {
            Cancel();
            SaveProfile(profile with { Remember=remember,SaveReactions=false });
            SaveReactions.IsChecked=false;
            string draft=Draft.Text;
            try { memory?.Clear(); }
            finally { Reset(); Draft.Text=draft; }
            Status.Text=PreferenceStatus;
        } catch(Exception error) {
            Remember.IsChecked=profile.Remember;
            Status.Text=Error(error);
        }
    }
}
