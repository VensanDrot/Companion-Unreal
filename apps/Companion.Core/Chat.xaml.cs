using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Threading;

namespace Companion;

public partial class Chat : Window
{
    private readonly Providers cloud;
    private readonly List<Turn> history=[];
    private Profile profile=new();
    private uint? avatar;
    private CompanionStore? account;
    private readonly List<TextBlock> assistantLabels=[];
    private void SaveProfile(Profile next)
    {
        if(account==null) throw new UserError("Could not open your companion profile.");
        account.Save(next);
        if(profile.Name!=next.Name)
            foreach(var label in assistantLabels) label.Text=next.Name;
        profile=next;
    }
    private byte posture,sequence,lastMood;
    private CancellationTokenSource? operation;
    private Wave? speaker,mic;
    private Frame frame;
    private bool settings;
    private bool hasAI,hasVoice,previewing;
    private Func<string,bool> hasKey=provider=>Vault.Get(provider).Length>0;
    private SpeechOption SelectedModel=>ModelChoice.SelectedItem as SpeechOption??Providers.Model(null);
    private Reply Sample=>Providers.Audition((byte)Math.Max(0,MoodChoice.SelectedIndex));
    private bool VoiceReady=>hasVoice && !profile.Muted && Providers.VoiceIdValid(profile.VoiceId);

    public Chat():this(new Providers()) { }
    internal Chat(Providers provider)
    {
        cloud=provider;
        InitializeComponent();
        Height=Math.Clamp(SystemParameters.WorkArea.Height-40,MinHeight,Height);
        foreach(var toggle in new[]{Remember,SaveReactions,Muted,EveryMessage})
            toggle.Click+=AnimateSwitch;
        ChatModelChoice.OnListModels=token=>Ai.Password.Length>0
            ? throw new UserError("Save your new OpenAI key before checking access.") : cloud.ListedModels(token);
        ChatModelChoice.ItemsSource=ChatModels.Options;
        ChatModelChoice.SelectedItem=ChatModels.Find(profile.ChatModel);
        Options.DropDownOpened+=(_,_)=>{ if(previewing) Cancel(); };
        ModelChoice.ItemsSource=Providers.SpeechModels;
        ModelChoice.SelectedItem=Providers.Model(profile.SpeechModel);
        MoodChoice.ItemsSource=Providers.Moods.Select(m=>char.ToUpperInvariant(m[0])+m[1..]).ToArray();
        void Edited() {
            if(previewing) Cancel();
            SampleLine.Text="“"+Sample.Text+"”";
        }
        MoodChoice.SelectionChanged+=(_,_)=>Edited();
        ModelChoice.SelectionChanged+=(_,_)=>Edited();
        Options.OnCustomVoice=SetVoiceId;
        El.PasswordChanged+=(_,_)=>{ Edited(); ResetVoices(); };
        MoodChoice.SelectedIndex=1;
        captureTick.Tick+=PollMic;
        StartFriends();
        SetupHands();
        WatchPreferences();
        Closing+=(_,args)=>{
            FlushText();
            ResetVoices();
            if(Application.Current.ShutdownMode==ShutdownMode.OnExplicitShutdown) {
                args.Cancel=true;
                Cancel();
                Ai.Clear(); El.Clear(); Hide();
            }
        };
        Deactivated+=(_,_)=>{if(mic!=null) Cancel();};
        PreviewKeyDown+=(_,e)=>{if(e.Key==System.Windows.Input.Key.Escape){ if(!DismissPicker()) { DisableHands(); Cancel(); } e.Handled=true; }};
    }
    internal Frame State()
    {
        if(speaker==null) return frame.Stage==0 && Addressed?new Frame(1,sequence):frame;
        var (shape,level)=speaker.Mouth();
        return frame with {Shape=shape,Volume=level};
    }
    internal void Command(byte command,byte activity,uint id)
    {
        posture=activity;
        if(avatar==null) {
            avatar=id;
            try {
                account=CompanionStore.Open(id);
                profile=account.Load();
                memory=account.Memory;
            } catch(Exception) {
                profile=new Profile(Remember:false);
                account=null; memory=null;
            }
            clock.PausedUntil=profile.PausedUntil;
            clock.Reset(DateTime.UtcNow,profile.CheckIns);
            Reset();
            View(false);
            if(account==null) Status.Text="Could not open local storage. This session is temporary.";
        } else if(avatar!=id) {
            // Appearance changes preserve drafts, in-flight replies and mic mode.
            avatar=id;
            if(sharing!=null) EndShare();
        }
        if(command==3) { Cancel(); return; }
        if(command==5) { CheckIn(true); return; }
        if(command!=1 && command!=2 && command!=7) return;
        if(!IsVisible || command==2 || command==7 || settings || Browsing || greeting!=null) {
            Cancel();
            View(command==2 || command==7 || !hasAI);
            if(command==7) { ShowTab(CheckInTab); Ready(); }
        }
        if(!settings && File.Exists(LocalSpeech.Model)) _=LocalSpeech.Warm();
        Show(); WindowState=WindowState.Normal; Activate();
        if(!settings) Draft.Focus();
        else if(KeyPage.IsVisible) Ai.Focus();
    }
    private void Reset()
    {
        storageFailed=false;
        ArchiveRows.Children.Clear(); SearchText.Clear();
        history.Clear(); ThreadView.Children.Clear(); assistantLabels.Clear(); Draft.Clear(); lastMood=0;
        ThreadView.Children.Add(new TextBlock { Text=profile.Remember?"Your chats stay with you across all models.":"Chat lasts for this session.",
            FontSize=13,Foreground=Brush("#BAB7CF"),Margin=new Thickness(0,4,0,16) });
        if(profile.Remember && memory!=null) {
            try {
                history.AddRange(memory.Read());
                foreach(var turn in history) Add(turn.content,turn.role=="user");
            } catch(Exception) {
                storageFailed=true;
                Add("Could not open saved memory. Chat is temporary until you clear it or restart.",false);
            }
        }
        Summary();
    }
    private void View(bool config)
    {
        FlushText();
        bool changing=config!=settings || Browsing;
        loadingPreferences=true;
        try {
            BindView(config);
        } finally { loadingPreferences=false; }
        if(config) _=LoadVoiceList();
        if(changing) (config?Prefs:Talk).Reveal(0,7);
        Summary();
        UpdateHands();
        Ready();
    }
    private void BindView(bool config)
    {
        Archive.Visibility=Visibility.Collapsed;
        ArchiveRows.Children.Clear(); SearchText.Clear(); archiveQuery="";
        HistoryButton.Visibility=!config && profile.Remember && !storageFailed?Visibility.Visible:Visibility.Collapsed;
        ResetVoices();
        settings=config;
        Ai.Clear(); El.Clear();
        hasAI=hasKey("OpenAI");
        hasVoice=hasKey("ElevenLabs");
        AiLabel.Text="OpenAI API key"+(hasAI?"  ·  Saved":"");
        ElLabel.Text="ElevenLabs API key"+(hasVoice?"  ·  Saved":"");
        Toggle.Content=config?"Chat":"Settings";
        TitleText.Text=config?"Settings":profile.Name;
        Talk.Visibility=config?Visibility.Collapsed:Visibility.Visible;
        Prefs.Visibility=config?Visibility.Visible:Visibility.Collapsed;
        var activeModel=ChatModels.Find(profile.ChatModel);
        Sub.Text=config?profile.Name:(activeModel?.Name??"Choose a model")+(VoiceReady?"   ·   Voice on":"   ·   Text replies");
        ChatModelChoice.SelectedItem=activeModel;
        Nickname.Text=profile.Name;
        Persona.Text=profile.Personality;
        voiceId=profile.VoiceId;
        MoodChoice.SelectedIndex=profile.PreviewMood;
        ScreenQuality.SelectedIndex=profile.ImageQuality;
        ModelChoice.SelectedItem=Providers.Model(profile.SpeechModel);
        Muted.IsChecked=profile.Muted;
        if(config) { activeTab=-1; LoadPreferences(); ShowTab(hasAI?ProfileTab:KeysTab); }
    }
    private void ChatModelChanged(object? sender,EventArgs e)
    {
        if(ChatModelChoice.SelectedItem is ChatModelOption choice) {
            var price=choice.CostPerThousandTurns(1000,100);
            ModelCost.Text=FormattableString.Invariant($"≈ ${price:F2} per 1,000 turns  ·  1,000 in / 100 out each, excluding voice.");
        } else ModelCost.Text="Select a supported model to continue.";
        RefreshEstimate();
    }
    private void SelectTab(object sender,RoutedEventArgs e)
    {
        if(sender is not RadioButton tab || activeTab==TabStrip.Children.IndexOf(tab)) return;
        if(previewing) Cancel();
        Options.StopSample();
        ShowTab(tab);
        Ready();
    }
    private void ShowTab(RadioButton tab)
    {
        MoveToTab(tab);
        tab.IsChecked=true;
        IdentityPage.Visibility=tab==ProfileTab?Visibility.Visible:Visibility.Collapsed;
        VoicePage.Visibility=tab==VoiceTab?Visibility.Visible:Visibility.Collapsed;
        CheckInPage.Visibility=tab==CheckInTab?Visibility.Visible:Visibility.Collapsed;
        KeyPage.Visibility=tab==KeysTab?Visibility.Visible:Visibility.Collapsed;
        ScreensPage.Visibility=tab==ScreensTab?Visibility.Visible:Visibility.Collapsed;
        if(tab==ScreensTab) { SharingStatus(); RefreshEstimate(); }
        if(settings && tab==VoiceTab && !voiceListRequested) _=LoadVoiceList();
        SettingsScroll.ScrollToTop();
    }
    private void Ready()
    {
        UpdateIndicator();
        Stop.IsEnabled=operation!=null || speech!=null;
        Mic.Content=mic==null?"Hold to talk":profile.Dictation==2?"Release to review":"Release to send";
        PreviewButton.IsEnabled=operation==null || previewing;
        PreviewButton.Content=previewing?"Stop preview":"Generate preview";
        Status.Text=settings?PreferenceStatus:!hasAI?"Add your OpenAI key in Settings.":
            VoiceReady?"Ready   ·   Enter to send":"Text mode   ·   Configure speech in Settings";
    }
    private static Brush Brush(string hex)=>(Brush)new BrushConverter().ConvertFromString(hex)!;
    private Border Message(string text,bool user)
    {
        var b=new Border {Background=Brush(user?"#493667":"#292B39"),Padding=new Thickness(14,10,14,12),
            HorizontalAlignment=user?HorizontalAlignment.Right:HorizontalAlignment.Left,CornerRadius=new CornerRadius(14),
            Margin=new Thickness(user?38:0,0,user?0:38,10)};
        var panel=new StackPanel();
        panel.Children.Add(new TextBlock{Text=user?"You":profile.Name,Foreground=Brush(user?"#E2C8FF":"#9DE6D1"),FontSize=12,FontWeight=FontWeights.SemiBold});
        panel.Children.Add(new TextBlock {Text=text,TextWrapping=TextWrapping.Wrap,FontSize=15,LineHeight=21,Margin=new Thickness(0,4,0,0)});
        b.Child=panel;
        return b;
    }
    private void Add(string text,bool user)
    {
        var row=Message(text,user);
        ThreadView.Children.Add(row);
        if(!user) assistantLabels.Add((TextBlock)((StackPanel)row.Child).Children[0]);
        if(ThreadView.Children.Count>ConversationMemory.PageSize+1) {
            if(ThreadView.Children[1] is Border {Child:StackPanel panel}) assistantLabels.Remove((TextBlock)panel.Children[0]);
            ThreadView.Children.RemoveAt(1);
        }
        Feed.ScrollToEnd();
    }
    private void OnToggle(object s,RoutedEventArgs e)
    {
        if(settings) { OnSave(s,e); return; }
        Cancel();
        View(!Browsing);
    }
    private void OnSave(object s,RoutedEventArgs e)
    {
        Cancel();
        try {
            if(ChatModelChoice.SelectedItem is not ChatModelOption) {
                ShowTab(ProfileTab);
                throw new UserError("Choose an OpenAI conversation model.");
            }
            if(!new WakeGate(false,Nickname.Text.Trim()).HasName) { ShowTab(ProfileTab); throw new UserError("Enter a name you can say aloud."); }
            var next=ReadPreferences();
            Vault.Save("OpenAI",Ai.Password); Vault.Save("ElevenLabs",El.Password);
            textSave.Stop();
            SaveProfile(next);
            preferenceError=null;
            clock.Reset(DateTime.UtcNow,profile.CheckIns);
            View(false); Draft.Focus();
        } catch(Exception error) { Status.Text=Error(error); }
    }
    private void OnForget(object s,RoutedEventArgs e)
    {
        if(MessageBox.Show(this,"Remove both saved Companion API keys from this PC?","Companion",MessageBoxButton.YesNo)!=MessageBoxResult.Yes) return;
        Cancel();
        DisableHands();
        try { Vault.Forget("OpenAI"); Vault.Forget("ElevenLabs"); EndShare(); View(true); Status.Text="Saved keys removed."; }
        catch(Exception ex) { Status.Text=Error(ex); }
    }
    private Providers DraftVoiceProvider()
    {
        string key=El.Password.Trim();
        return key.Length>0?new Providers(keys:provider=>provider=="ElevenLabs"?key:""):cloud;
    }
    private async Task Play(Providers api,Reply reply,string id,string model,CancellationToken token)
    {
        await foreach(var part in api.Speak(reply,id,token,model)) {
            token.ThrowIfCancellationRequested();
            speaker??=new Wave(preview:previewing);
            speaker.Enqueue(part);
            frame=new(3,sequence,reply.Mood,reply.Gesture);
            Status.Text=(previewing?"Previewing":"Speaking")+"   ·   "+Providers.Moods[reply.Mood];
        }
        speaker?.FinishOutput();
        while(speaker!=null && !speaker.Done) await Task.Delay(20,token);
        token.ThrowIfCancellationRequested();
    }
    private async void OnPreview(object s,RoutedEventArgs e)
    {
        if(previewing) { Cancel(); return; }
        using var op=Begin();
        previewing=true;
        Ready();
        Status.Text="Preparing a short ElevenLabs preview…";
        frame=new(2,++sequence);
        try {
            await Play(DraftVoiceProvider(),Sample,voiceId,SelectedModel.Id,op.Token);
            Complete(op,"Preview finished.");
        } catch(Exception error) { Complete(op,Error(error)); }
    }
    private void OnStop(object s,RoutedEventArgs e) { Cancel(); }
    private void OnClear(object s,RoutedEventArgs e)
    {
        if(MessageBox.Show(this,"Delete the entire saved conversation across all models and clear chat?","Companion",MessageBoxButton.YesNo)!=MessageBoxResult.Yes) return;
        Cancel();
        try { memory?.Clear(); Reset(); HistoryButton.Visibility=profile.Remember?Visibility.Visible:Visibility.Collapsed; Status.Text="Conversation cleared."; }
        catch(Exception ex) { Status.Text=Error(ex); }
    }
    private void Key(object s,KeyEventArgs e)
    {
        if(e.Key!=System.Windows.Input.Key.Enter || (Keyboard.Modifiers & ModifierKeys.Shift)!=0) return;
        e.Handled=true; OnSend(s,e);
    }
    private void OnSend(object s,RoutedEventArgs e)
    {
        string text=Draft.Text.Trim();
        if(text.Length==0) return;
        if(text.Length>1800) { Status.Text="Shorten your message to 1,800 characters."; return; }
        if(!hasAI) { View(true); return; }
        Draft.Clear(); Draft.Focus();
        _=Converse(text);
    }
    private void Cancel()
    {
        Options.StopSample();
        previewing=false;
        var prior=operation;
        operation=null;
        prior?.Cancel();
        PauseHands();
        StopMic();
        DismissGreeting();
        speaker?.Dispose(); speaker=null;
        frame=default;
        clock.Reset(DateTime.UtcNow,profile.CheckIns);
        Ready();
    }
    private CancellationTokenSource Begin()
    {
        Cancel();
        operation=new CancellationTokenSource(TimeSpan.FromSeconds(70));
        Ready();
        return operation;
    }
    private void Complete(CancellationTokenSource op,string? note=null)
    {
        if(operation!=op) return;
        previewing=false;
        operation=null; speaker?.Dispose(); speaker=null; frame=default;
        resumeAt=DateTime.UtcNow.AddMilliseconds(550);
        clock.Reset(DateTime.UtcNow,profile.CheckIns);
        Ready();
        if(note!=null) Status.Text=note;
    }
    private static string Error(Exception ex)=>ex switch {
        UserError u=>u.Message,
        OperationCanceledException=>"That took too long. Try again.",
        HttpRequestException=>"Connection failed. Check your internet connection.",
        IOException or UnauthorizedAccessException=>"Could not read or save local settings.",
        _=>"Unexpected response. Check the provider and try again."
    };
    private async Task Converse(string text,bool spontaneous=false,WindowShare? target=null,bool automatic=false,bool handsFree=false)
    {
        using var op=Begin();
        var token=op.Token;
        frame=new(2,++sequence);
        try {
            var context=Recall(text,spontaneous);
            if(!spontaneous) {
                RememberTurn(new("user",text));
                clock.Reset(DateTime.UtcNow,profile.CheckIns,true);
                Add(text,true);
            }
            // Only submitted user turns reach here. Local speech previews,
            // rejected wake words and unsubmitted drafts never take a snapshot.
            if(!spontaneous && MessageScreens) target=sharing;
            ScreenFrame[]? images=null;
            bool captureFailed=false;
            Reply reply;
            try {
                if(target!=null) {
                    Status.Text=target.AllScreens?"Taking display snapshots…":"Reading the shared window…";
                    try {
                        images=await CaptureForTurn(target,automatic,token);
                    } catch(UserError) when(!spontaneous && target.AllScreens) {
                        // Keep chat usable when a monitor goes away mid-capture.
                        captureFailed=true;
                    }
                    token.ThrowIfCancellationRequested();
                    if(target!=sharing || !target.Ready(automatic) || (automatic && !FreeForChat())) { Complete(op); return; }
                }
                Status.Text="Thinking…";
                reply=await cloud.Answer(profile,context,text,lastMood,posture==1,spontaneous,token,images);
            } finally { if(images!=null) foreach(var image in images) Array.Clear(image.Bytes); }
            token.ThrowIfCancellationRequested();
            if(automatic && !FreeForChat()) { Complete(op); return; }
            RememberTurn(new("assistant",reply.Text,images!=null && !profile.SaveReactions));
            lastMood=reply.Mood;
            Add(reply.Text,false);
            if((spontaneous || handsFree) && (!IsVisible || settings || WindowState==WindowState.Minimized || !IsActive)) Greet(reply.Text);
            bool performed=false;
            string? note=storageFailed?"Could not save memory. This chat is temporary.":
                captureFailed?"Screen capture unavailable. Sent your message as text only.":null;
            if(VoiceReady) {
                Status.Text="Preparing voice…";
                try {
                    await Play(cloud,reply,profile.VoiceId,profile.SpeechModel,token);
                    performed=true;
                } catch(Exception ex) when(!token.IsCancellationRequested) {
                    if(operation!=op) return;
                    performed=speaker!=null;
                    note=Error(ex);
                    speaker?.Dispose(); speaker=null;
                }
            }
            token.ThrowIfCancellationRequested();
            if(!performed) {
                frame=new(3,sequence,reply.Mood,reply.Gesture);
                Status.Text=note??"Text reply   ·   "+Providers.Moods[reply.Mood];
                await Task.Delay(Math.Clamp(reply.Text.Length*40,1700,5500),token);
            }
            Complete(op,note);
        } catch(Exception error) {
            if(handsFree && operation==op) {
                DisableHands();
                if(!IsVisible || !IsActive) Greet("Hands-free stopped. "+Error(error));
            }
            Complete(op,Error(error));
        }
    }
}
