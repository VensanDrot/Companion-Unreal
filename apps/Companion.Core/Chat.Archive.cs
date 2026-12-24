using System.Windows;
using System.Windows.Input;

namespace Companion;

public partial class Chat
{
    private int archivePage;
    private string archiveQuery="";
    private bool Browsing=>Archive.Visibility==Visibility.Visible;

    private void OpenArchive(object sender,RoutedEventArgs args)
    {
        if(!profile.Remember || memory==null || storageFailed) return;
        Cancel();
        Talk.Visibility=HistoryButton.Visibility=Visibility.Collapsed;
        Archive.Visibility=Visibility.Visible;
        Archive.Reveal(0,7);
        Toggle.Content="Chat";
        TitleText.Text="History";
        Sub.Text=profile.Name;
        SearchText.Clear();
        archiveQuery="";
        LoadArchive(0);
        SearchText.Focus();
    }
    private void SearchArchive(object sender,RoutedEventArgs args)
    {
        archiveQuery=SearchText.Text.Trim();
        LoadArchive(0);
    }
    private void SearchKey(object sender,KeyEventArgs args)
    {
        if(args.Key==System.Windows.Input.Key.Enter) { args.Handled=true; SearchArchive(sender,args); }
    }
    private void OlderPage(object sender,RoutedEventArgs args)=>LoadArchive(archivePage+1);
    private void NewerPage(object sender,RoutedEventArgs args)=>LoadArchive(Math.Max(0,archivePage-1));
    private void LoadArchive(int page)
    {
        if(memory==null) return;
        try {
            var turns=memory.Read(page,archiveQuery);
            if(page>0 && turns.Count==0) { Older.IsEnabled=false; Status.Text="Beginning of history."; return; }
            ArchiveRows.Children.Clear();
            foreach(var t in turns) ArchiveRows.Children.Add(Message(t.content,t.role=="user"));
            archivePage=page;
            PageLabel.Text="Page "+(page+1);
            Older.IsEnabled=turns.Count==ConversationMemory.PageSize;
            Newer.IsEnabled=page>0;
            Status.Text=turns.Count==0?"No messages found.":"Newest page first  ·  Search matches whole words on this PC.";
            ArchiveScroll.ScrollToEnd();
        } catch(Exception) { Status.Text="Could not open this page of history."; }
    }
    private void RememberTurn(Turn turn)
    {
        history.Add(turn);
        if(history.Count>ConversationMemory.PageSize) history.RemoveAt(0);
        if(!profile.Remember || storageFailed || memory==null || turn.Visual) return;
        try { memory.Append(turn); }
        catch(Exception) { storageFailed=true; Summary(); }
    }
    private Turn[] Recall(string text,bool spontaneous)
    {
        if(profile.Remember && !storageFailed && memory!=null) {
            try { return memory.Recall(text,spontaneous).Concat(history).ToArray(); }
            catch(Exception) { storageFailed=true; Summary(); }
        }
        return history.ToArray();
    }
}
