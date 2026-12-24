using System.Collections;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Threading;

namespace Companion;

// Results have their own highlight. Typing, scrolling and cancelling must never
// change the profile, voice ID or shared window.
public partial class SearchPicker : UserControl
{
    private object[] entries=[];
    private object? selected;
    private HashSet<string>? listed;
    private CancellationTokenSource? lookup;
    public string Noun { get; set; }="option";
    internal string? PlaceholderText {
        get=>Prompt.Text;
        set=>Prompt.Text=value??"Choose a "+Noun;
    }
    public event EventHandler? SelectionChanged;
    public event EventHandler? DropDownOpened;
    internal Func<CancellationToken,Task<HashSet<string>>>? OnListModels { get; set; }
    internal Action<string>? OnCustomVoice { get; set; }
    internal bool IsDropDownOpen { get=>Flyout.IsOpen; set=>Flyout.IsOpen=value; }
    internal IReadOnlyList<object> Items=>entries;
    internal IEnumerable? ItemsSource {
        set {
            entries=value?.Cast<object>().ToArray()??[];
            SelectedItem=null;
            if(IsDropDownOpen) Refresh();
        }
    }
    internal int SelectedIndex {
        get=>Array.IndexOf(entries,selected);
        set=>SelectedItem=value>=0 && value<entries.Length?entries[value]:null;
    }
    internal object? SelectedItem {
        get=>selected;
        set {
            if(Equals(value,selected)) return;
            selected=value;
            Selection.Content=selected;
            Prompt.Visibility=value==null?Visibility.Visible:Visibility.Collapsed;
            AutomationProperties.SetItemStatus(Face,value?.ToString()??"");
            SelectionChanged?.Invoke(this,EventArgs.Empty);
        }
    }

    public SearchPicker()
    {
        InitializeComponent();
        Loaded+=(_,_)=>{
            bool models=OnListModels!=null;
            Listed.Visibility=Prices.Visibility=models?Visibility.Visible:Visibility.Collapsed;
            bool voice=Noun=="voice";
            SampleStatus.Visibility=voice?Visibility.Visible:Visibility.Collapsed;
            if(string.IsNullOrEmpty(Prompt.Text)) PlaceholderText=null;
            Placeholder.Text=voice?"Search by voice name or ID":"Search "+Noun+"s";
            AutomationProperties.SetName(Query,Placeholder.Text);
            Results.ItemTemplate=(DataTemplate)Resources[models?"ModelRow":voice?"VoiceRow":"SimpleRow"];
            Selection.ContentTemplate=voice?(DataTemplate)Resources["VoiceName"]:Results.ItemTemplate;
        };
        IsVisibleChanged+=(_,_)=>{ if(!IsVisible) IsDropDownOpen=false; };
    }

    private void Opened(object sender,EventArgs e)
    {
        DropDownOpened?.Invoke(this,EventArgs.Empty);
        Query.Clear();
        Refresh();
        Panel.Reveal(0,5);
        Dispatcher.BeginInvoke(DispatcherPriority.Input,()=>{
            if(IsDropDownOpen) Query.Focus();
        });
    }
    private void Closed(object sender,EventArgs e)
    {
        StopSample();
        var pending=lookup;
        lookup=null;
        pending?.Cancel();
        Listed.IsEnabled=Results.IsEnabled=true;
        Listed.Content="My key";
        listed=null;
        Listed.IsChecked=false;
        Results.ItemsSource=null;
    }
    private void FilterChanged(object sender,TextChangedEventArgs e)
    {
        Placeholder.Visibility=Query.Text.Length==0?Visibility.Visible:Visibility.Collapsed;
        ClearSearch.Visibility=Query.Text.Length==0?Visibility.Collapsed:Visibility.Visible;
        if(IsDropDownOpen) Refresh();
    }
    private void ClearFilter(object sender,RoutedEventArgs e) { Query.Clear(); Query.Focus(); }
    private void Refresh()
    {
        StopSample();
        SampleStatus.Text="Samples · No credits";
        var words=Query.Text.Split([' ','-'],StringSplitOptions.RemoveEmptyEntries|StringSplitOptions.TrimEntries);
        var matches=entries.Where(item=>{
            if(listed!=null && (item is not ChatModelOption option || !listed.Contains(option.Id))) return false;
            string value=item switch {
                ChatModelOption model=>model.Name,
                Voice voice=>voice.Name+" "+voice.Id,
                _=>item.ToString()??""
            };
            return words.All(w=>value.Contains(w,StringComparison.OrdinalIgnoreCase));
        }).ToArray();
        Results.ItemsSource=matches;
        bool custom=matches.Length==0 && OnCustomVoice!=null && Providers.VoiceIdValid(Query.Text.Trim());
        UseCustom.Visibility=custom?Visibility.Visible:Visibility.Collapsed;
        Count.Text=$"{matches.Length} {Noun}{(matches.Length==1?"":"s")}"+(listed==null?"":" on key");
        Empty.Visibility=matches.Length==0?Visibility.Visible:Visibility.Collapsed;
        Empty.Text=listed?.Count==0?"No compatible models listed for this key. Turn off My key to see all.":
            custom?"No matches. If you pasted a voice ID, you can use it directly.":
            words.Length>0 && Noun=="voice"?"No matches. Try another name or paste a full voice ID.":
            words.Length>0?"No matches. Try a different search.":"No "+Noun+"s available.";
        if(matches.Length>0) {
            int exact=Noun=="voice"?Array.FindIndex(matches,item=>item is Voice v && v.Id==Query.Text.Trim()):-1;
            Highlight(words.Length>0?Math.Max(0,exact):Math.Max(0,Array.IndexOf(matches,selected)));
        }
    }
    private void Highlight(int index)
    {
        if(Results.Items.Count==0) return;
        Results.SelectedIndex=Math.Clamp(index,0,Results.Items.Count-1);
        Results.ScrollIntoView(Results.SelectedItem);
    }
    private async void ToggleListed(object sender,RoutedEventArgs e)
    {
        if(Listed.IsChecked!=true || OnListModels==null) {
            listed=null; Refresh(); Query.Focus(); return;
        }
        using var op=new CancellationTokenSource(TimeSpan.FromSeconds(12));
        lookup=op;
        Listed.IsEnabled=false;
        Listed.Content="Checking…";
        Results.IsEnabled=false;
        try {
            var ids=await OnListModels(op.Token);
            op.Token.ThrowIfCancellationRequested();
            listed=ids;
            Refresh();
        } catch(Exception ex) {
            if(lookup!=op || !IsDropDownOpen) return;
            Listed.IsChecked=false;
            Empty.Text=ex is UserError ? ex.Message : "Could not check the key. All models are shown.";
            Empty.Visibility=Visibility.Visible;
        } finally {
            if(lookup==op) {
                lookup=null;
                Listed.IsEnabled=Results.IsEnabled=true;
                Listed.Content="My key";
                if(IsDropDownOpen) Query.Focus();
            }
        }
    }
    private void FaceKeys(object sender,KeyEventArgs e)
    {
        if(e.Key is Key.Enter or Key.Down or Key.Up or Key.F4) {
            IsDropDownOpen=true;
            e.Handled=true;
        }
    }
    private void ListKeys(object sender,KeyEventArgs e)
    {
        if(e.Key==Key.Space && Keyboard.Modifiers==ModifierKeys.Control && Results.SelectedItem is Voice) {
            e.Handled=true;
            if(Results.ItemContainerGenerator.ContainerFromIndex(Results.SelectedIndex) is ListBoxItem row &&
               FindSampleButton(row) is Button button) ToggleSample(button);
            return;
        }
        if(e.Key==Key.Escape) { CloseMenu(); e.Handled=true; return; }
        if(e.Key==Key.Tab) {
            if(Listed.IsVisible && Listed.IsEnabled && Query.IsKeyboardFocused && Keyboard.Modifiers==ModifierKeys.None)
                Listed.Focus();
            else if(Listed.IsKeyboardFocused && Keyboard.Modifiers==ModifierKeys.Shift) Query.Focus();
            else CloseMenu();
            e.Handled=true;
            return;
        }
        if(e.Key==Key.Enter && !Listed.IsKeyboardFocused && !ClearSearch.IsKeyboardFocused) {
            CommitHighlight(); e.Handled=true; return;
        }
        int delta=e.Key switch { Key.Down=>1, Key.Up=>-1, Key.PageUp=>-7, Key.PageDown=>7, _=>0 };
        if(delta!=0) { Highlight(Results.SelectedIndex+delta); e.Handled=true; }
    }
    private void PickRow(object sender,MouseButtonEventArgs e)
    {
        // The sample button lives inside the row. Let it receive mouse-up
        // even when this is already the selected or highlighted row.
        if(e.OriginalSource is DependencyObject hit && !IsSampleHit(hit) &&
           ItemsControl.ContainerFromElement(Results,hit) is ListBoxItem row && row.IsSelected) {
            CommitHighlight(); e.Handled=true;
        }
    }
    private void CloseMenu() { IsDropDownOpen=false; Face.Focus(); }
    private void CustomClicked(object sender,RoutedEventArgs args)=>CommitCustom();
    private void CommitCustom()
    {
        if(!IsDropDownOpen || UseCustom.Visibility!=Visibility.Visible) return;
        var id=Query.Text.Trim();
        CloseMenu();
        OnCustomVoice?.Invoke(id);
    }
    internal void CommitHighlight()
    {
        if(UseCustom.Visibility==Visibility.Visible && Query.Text.Trim().Length==20) { CommitCustom(); return; }
        if(!Results.IsEnabled || Results.SelectedItem is not object item) return;
        CloseMenu();
        SelectedItem=item;
    }
}
