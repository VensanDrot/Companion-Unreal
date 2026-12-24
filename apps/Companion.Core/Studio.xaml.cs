using System.Runtime.InteropServices;
using System.Windows.Interop;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;
using System.Text.RegularExpressions;
using System.Globalization;
using IconPath=System.Windows.Shapes.Path;

namespace Companion;

public partial class Studio : Window
{
    private sealed record Model(uint Id,string Kind,string Source,string Label);
    private sealed record MotionItem(uint Id,string Group,string Title);
    private static readonly string GalleryPath=Program.InstalledGallery ??
        Path.GetFullPath(Path.Combine(AppContext.BaseDirectory,"../../apps/Companion.Unreal/Saved/Gallery"));
    private readonly List<Model> models=[];
    private readonly List<MotionItem> motions=[];
    private readonly Dictionary<uint,BitmapSource> images=[];
    private readonly Dictionary<uint,Border> cards=[];
    private readonly List<Button> tabs=[];
    private readonly Action<byte,uint> send;
    private readonly DispatcherTimer timer=new(){Interval=TimeSpan.FromMilliseconds(480)};
    private static readonly string[] Titles=["Models","Behavior","Animations","Portal props"];
    private static readonly string[] Colors=["#DED4FF","#FFDFD4","#C9EFE8","#D7E8FF","#FFE9BA","#F9D6EB"];
    private static readonly Brush Ink=Paint("#29263B"),Grey=Paint("#736F87"),Purple=Paint("#6850DF");
    internal Action<byte>? ChatRequested;
    internal byte Posture {get;private set;}
    internal uint Current {get;private set;}
    private int page,flags=63,mode=1,pixels=700;
    private uint selected,awaiting;
    private bool picking,updating,changing;
    private DateTime written,noticeUntil,changeAt,editAt;
    private string note="";
    private readonly Dictionary<int,ToggleButton> switches=[];
    private readonly Dictionary<int,Button> modes=[];
    private Slider? slider;
    private TextBlock? readout;

    internal Studio(Action<byte,uint> post)
    {
        InitializeComponent();
        send=post;
        var bounds=SystemParameters.WorkArea;
        var scale=Math.Min(1,Math.Min((bounds.Width-12)/Width,(bounds.Height-12)/Height));
        Width*=scale; Height*=scale;
        string[] icons=[
            "M3 5 Q3 3 5 3 H8 V9 H3Z M14 3 H19 Q21 3 21 5 V9 H14Z M3 14 H9 V21 H5 Q3 21 3 19Z M14 14 H21 V19 Q21 21 19 21 H14Z",
            "M3 6 H8 M14 6 H21 M3 18 H13 M19 18 H21 M8 6 A3 3 0 1 0 14 6 A3 3 0 1 0 8 6 M13 18 A3 3 0 1 0 19 18 A3 3 0 1 0 13 18",
            "M12 2 A10 10 0 1 0 12 22 A10 10 0 1 0 12 2 M10 8 L16 12 L10 16 Z",
            "M12 2 L21 7 V17 L12 22 L3 17 V7 Z M3 7 L12 12 L21 7 M12 12 V22 M7.5 4.5 L16.5 9.5",
            "M5 3 H19 Q22 3 22 6 V15 Q22 18 19 18 H10 L4 22 V18 Q2 18 2 15 V6 Q2 3 5 3 M7 9 H17 M7 13 H13",
            "M8 6 A4 4 0 0 1 16 6 V11 A4 4 0 0 1 8 11 Z M4 11 A8 8 0 0 0 20 11 M12 19 V23 M8 23 H16"];
        for(int i=0;i<6;i++) {
            int index=i;
            var row=new StackPanel{Orientation=Orientation.Horizontal};
            row.Children.Add(Glyph(icons[i],19));
            row.Children.Add(Label(i<4?Titles[i]:i==4?"Chat":"Settings",14,null,true,new Thickness(12,0,0,0)));
            var button=Btn(row,()=>{if(index<4) {noticeUntil=default;Navigate(index);} else OpenChat(index==4?(byte)1:(byte)2);});
            button.HorizontalContentAlignment=HorizontalAlignment.Left;
            button.Height=44; button.Margin=new Thickness(0,0,0,5);
            (i<4?Navigation:VoiceNav).Children.Add(button);
            tabs.Add(button);
        }
        Activated+=(_,_)=>Topmost=true;
        Deactivated+=(_,_)=>Topmost=false;
        timer.Tick+=(_,_)=>Refresh();
        Closing+=(_,e)=>{e.Cancel=true;Hide();};
        IsVisibleChanged+=(_,_)=>{if(IsVisible) timer.Start(); else timer.Stop();};
    }
    private static Brush Paint(string hex)=>(Brush)new BrushConverter().ConvertFromString(hex)!;
    private static TextBlock Label(string text,double size,Brush? ink=null,bool bold=false,Thickness margin=default)
    {
        var v=new TextBlock {Text=text,FontSize=size,FontWeight=bold?FontWeights.SemiBold:FontWeights.Normal,
            TextTrimming=TextTrimming.CharacterEllipsis,VerticalAlignment=VerticalAlignment.Center,Margin=margin};
        if(ink!=null) v.Foreground=ink;
        return v;
    }
    private static IconPath Glyph(string path,int w,Brush? ink=null)
    {
        var icon=new IconPath {Data=Geometry.Parse(path),Width=w,Height=w,Stretch=Stretch.Uniform,StrokeThickness=1.65,
            StrokeLineJoin=PenLineJoin.Round,StrokeStartLineCap=PenLineCap.Round,StrokeEndLineCap=PenLineCap.Round,VerticalAlignment=VerticalAlignment.Center};
        if(ink==null) icon.SetBinding(IconPath.StrokeProperty,new System.Windows.Data.Binding("Foreground"){
            RelativeSource=new System.Windows.Data.RelativeSource(System.Windows.Data.RelativeSourceMode.FindAncestor,typeof(Button),1)});
        else icon.Stroke=ink;
        return icon;
    }
    private static Button Btn(object content,Action action)
    {
        var b=new Button{Content=content};
        b.Click+=(_,_)=>action();
        return b;
    }
    private static ScrollViewer Scroll(UIElement content)=>new(){Content=content,VerticalScrollBarVisibility=ScrollBarVisibility.Auto,HorizontalScrollBarVisibility=ScrollBarVisibility.Disabled};
    private static Border Box(UIElement child)=>new(){Child=child,BorderBrush=Paint("#E5E2EF"),BorderThickness=new Thickness(1),Background=Brushes.White,CornerRadius=new CornerRadius(14),Padding=new Thickness(16)};
    private static LinearGradientBrush Pastel(int index)
    {
        var c=(Color)ColorConverter.ConvertFromString(Colors[index%Colors.Length]);
        var light=Color.FromRgb((byte)((c.R+255)/2),(byte)((c.G+255)/2),(byte)((c.B+255)/2));
        return new LinearGradientBrush(light,c,65);
    }
    private void OpenChat(byte cmd)
    {
        Hide(); ChatRequested?.Invoke(cmd);
    }
    [DllImport("dwmapi.dll")]
    private static extern int DwmSetWindowAttribute(nint hwnd,int attribute,ref int value,int bytes);
    protected override void OnSourceInitialized(EventArgs e)
    {
        base.OnSourceInitialized(e);
        // Keep the HWND opaque so DWM can move the existing surface. Let Windows
        // clip the corners instead of compositing a shadow over every preview frame.
        if(OperatingSystem.IsWindowsVersionAtLeast(10,0,22000)) {
            const int CornerPreference=33;
            int round=2;
            DwmSetWindowAttribute(new WindowInteropHelper(this).Handle,CornerPreference,ref round,sizeof(int));
        }
    }
    private void Drag(object s,MouseButtonEventArgs e)
    {
        if(e.LeftButton==MouseButtonState.Pressed && e.OriginalSource is not Button) DragMove();
    }
    private void Dismiss(object s,RoutedEventArgs e)=>Hide();
    private void Minimize(object s,RoutedEventArgs e)=>WindowState=WindowState.Minimized;
    private void KeyPress(object s,KeyEventArgs e)
    {
        if(e.Key!=Key.Escape) return;
        if(RenameBox.IsVisible) ShowHero(); else Hide();
        e.Handled=true;
    }
    private void Exit(object s,RoutedEventArgs e)
    {
        if(MessageBox.Show(this,"Close the desktop companion?","Companion",MessageBoxButton.YesNo)==MessageBoxResult.Yes) send(8,1);
    }
    private void Import(object s,RoutedEventArgs e)
    {
        Topmost=false;
        picking=true; ImportButton.IsEnabled=false;
        Note("Choose a VRM or humanoid GLB file.");
        send(2,0);
    }
    private void Apply(object s,RoutedEventArgs e)
    {
        if(changing) return;
        if(Current==selected) {OpenChat(1);return;}
        changing=true; changeAt=DateTime.UtcNow;
        ActivateModel.IsEnabled=false;
        Note("Switching model…");send(1,selected);
    }
    private void Note(string message)
    {
        note=message;noticeUntil=DateTime.UtcNow.AddSeconds(5);
        Notice.Text=note; Notice.ToolTip=note;
    }
    internal void Command(byte cmd,byte activity,uint id)
    {
        Posture=activity;
        if(Current!=id) {
            Current=selected=id; changing=false;serial=0;
            if(IsVisible) { Navigate(page); Note("Model changed. Your conversation continues."); }
        }
        if(cmd!=6) return;
        ReadLibrary();
        Navigate(0);
        Refresh();
        Show(); WindowState=WindowState.Normal; Activate();
        Topmost=IsActive;
    }
    internal void Status(byte[] data)
    {
        if(data[0]==0x50) {PlaybackStatus(data);return;}
        if(data[0]==0x45) {
            Topmost=IsActive;
            picking=false; ImportButton.IsEnabled=true;
            if(data[2]==1) {
                awaiting=BitConverter.ToUInt32(data,4);written=default;
                Note("Imported. Select Use model when ready.");
            } else Note(data[2]==3?"Import canceled.":"Import failed. Choose a self-contained humanoid VRM or GLB.");
            return;
        }
        picking=data[7]!=0;
        ImportButton.IsEnabled=!picking;
        Rate.Text=data[6]>0?$"{data[6]} FPS   ·   UE 5.9":"Connected";
        if(DateTime.UtcNow>=editAt) {
            flags=data[2]; mode=data[3]; pixels=BitConverter.ToUInt16(data,4);
            Sync();
        }
    }
    private void Refresh()
    {
        ReadLibrary();
        if(selected!=0 && !images.ContainsKey(selected)) TryImage(selected);
        int loaded=0;
        foreach(var m in models) {
            if(images.ContainsKey(m.Id) || m.Id==selected) continue;
            TryImage(m.Id);
            if(images.ContainsKey(m.Id) && ++loaded==4) break;
        }
        if(changing && DateTime.UtcNow-changeAt>TimeSpan.FromSeconds(7)) {
            changing=false; ShowHero(); Note("Switch failed. Your previous model is still active.");
        }
        if(picking) Notice.Text="Importing locally…";
        else if(DateTime.UtcNow>noticeUntil) {
            HelpText();
        }
    }
    private void HelpText()
    {
            Notice.Text=page switch {
                0 when Program.InstalledGallery!=null=>"This edition includes one character. Customize her name and voice in Settings.",
                0=>"Same companion, new look. VRM or humanoid GLB up to 200 MB.",
                1=>"Behavior changes apply immediately.",
                2=>"Select a motion to play it on the desktop.",
                _=>"Choose an item for the active model."};
            Notice.ToolTip=null;
    }
    private string aliasFolder=GalleryPath;
    private string Alias(uint id)=>Path.Combine(aliasFolder,$"{id:X8}.name");
    private string Friendly(uint id,string label)
    {
        if(File.Exists(Alias(id))) return File.ReadAllText(Alias(id)).Trim();
        if(Regex.IsMatch(label,@"^(avatars?_)?[0-9A-Fa-f]{24,}$")) return $"Model {id:X8}";
        if(label=="VRM1_Constraint_Twist_Sample") return "VRM Sample";
        if(label=="CompanionWalk") return "Companion Walk";
        return label.Replace('_',' ');
    }
    private void ReadLibrary()
    {
        try {
            var path=Path.Combine(GalleryPath,"library.tsv");
            var stamp=File.GetLastWriteTimeUtc(path);
            if(!File.Exists(path) || stamp==written) return;
            var lines=File.ReadAllLines(path);
            var library=new List<Model>();
            motions.Clear();
            foreach(var line in lines) {
                var f=line.Split('\t');
                if(f.Length!=4) continue;
                if(f[0]=="A" && uint.TryParse(f[1],NumberStyles.HexNumber,CultureInfo.InvariantCulture,out uint key))
                    library.Add(new(key,f[2],f[3],Friendly(key,f[3])));
                if(f[0]=="M" && uint.TryParse(f[1],out uint n)) motions.Add(new(n,f[2],f[3]));
            }
            models.Clear();
            models.AddRange(library.OrderByDescending(m=>m.Id==Current).ThenBy(m=>m.Kind=="VRM"?0:m.Kind=="GLB"?1:2));
            if(awaiting!=0 && models.Any(m=>m.Id==awaiting)) {selected=awaiting; awaiting=0;}
            if(models.All(m=>m.Id!=selected)) selected=models.FirstOrDefault()?.Id??0;
            written=stamp;
            Navigate(page);
        } catch(Exception ex) when(ex is IOException or UnauthorizedAccessException) {Note("Waiting for the local library…");}
    }
    private void TryImage(uint id)
    {
        var path=Path.Combine(GalleryPath,$"{id:X8}-v2.bgra");
        if(!File.Exists(path)) return;
        try {
            const int dimension=1280;
            byte[] data=File.ReadAllBytes(path);
            if(data.Length!=dimension*dimension*4) return;
            int left=dimension,right=0,top=dimension,bottom=0;
            for(int y=0;y<dimension;y++) for(int x=0;x<dimension;x++) {
                if(data[(y*dimension+x)*4+3]<48) continue;
                left=Math.Min(left,x);right=Math.Max(right,x);top=Math.Min(top,y);bottom=Math.Max(bottom,y);
            }
            if(left>=right || top>=bottom) return;
            // Keep only the visible rectangle in the UI cache.
            int width=right-left+1,height=bottom-top+1;
            for(int y=0;y<height;y++)
                Buffer.BlockCopy(data,((top+y)*dimension+left)*4,data,y*width*4,width*4);
            var cut=BitmapSource.Create(width,height,96,96,PixelFormats.Pbgra32,null,data,width*4);
            cut.Freeze(); images[id]=cut;
            if(cards.TryGetValue(id,out var card)) ((Image)((Grid)card.Child).Children[0]).Source=cut;
            if(id==selected && (page==0 || serial==0)) {Hero.Source=cut;Rendering.Visibility=Visibility.Collapsed;}
        } catch(Exception ex) when(ex is IOException or UnauthorizedAccessException) { }
    }
    private void Rename(object s,RoutedEventArgs e)
    {
        if(RenameBox.Visibility==Visibility.Visible) {CommitName();return;}
        HeroTitle.Visibility=Visibility.Collapsed;
        RenameBox.Text=HeroTitle.Text; RenameBox.Visibility=Visibility.Visible;
        RenameBox.Focus(); RenameBox.SelectAll();
    }
    private void NameKey(object s,KeyEventArgs e) { if(e.Key==Key.Enter) CommitName(); }
    private void CommitName()
    {
        string name=RenameBox.Text.Trim();
        if(name.Length==0) {Note("Enter a model label.");return;}
        try {
            File.WriteAllText(Alias(selected),name);
            written=default; ReadLibrary(); Note("Model label saved. Change her wake name in Settings.");
        } catch(Exception ex) when(ex is IOException or UnauthorizedAccessException) { Note("Could not save that name."); }
    }
    private void Navigate(int index)
    {
        page=index;
        for(int i=0;i<4;i++) {
            tabs[i].Background=i==page?Paint("#E7E1FF"):Brushes.Transparent;
            tabs[i].Foreground=i==page?Purple:Paint("#656177");
        }
        if(page!=0) selected=Current;

        Heading.Text=Titles[index];
        CountText.Text=(page==0?models.Count:motions.Count).ToString();
        Badge.Visibility=page is 0 or 2?Visibility.Visible:Visibility.Collapsed;
        ImportButton.Visibility=page==0 && Program.InstalledGallery==null?Visibility.Visible:Visibility.Collapsed;
        Pages.Children.Clear();cards.Clear();actions.Clear();items.Clear();modes.Clear();switches.Clear(); slider=null;
        Pages.Children.Add(page switch {0=>Library(),1=>Behavior(),2=>Animations(),_=>Props()});
        ShowHero();
        if(DateTime.UtcNow>=noticeUntil) HelpText();
    }
    private void ShowHero()
    {
        var m=models.FirstOrDefault(x=>x.Id==selected);
        HeroTitle.Visibility=Visibility.Visible;RenameBox.Visibility=Visibility.Collapsed;
        HeroTitle.Text=m?.Label??"Loading library";
        HeroTitle.ToolTip=m?.Source;
        Hero.Source=images.GetValueOrDefault(selected);
        Rendering.Visibility=Hero.Source==null?Visibility.Visible:Visibility.Collapsed;
        Backdrop.Background=Pastel(Math.Max(0,models.FindIndex(x=>x.Id==selected)));
        ActivateModel.IsEnabled=m!=null && !changing;
        ActivateModel.Content=selected==Current?"Open chat":"Use model";
        EditName.IsEnabled=m!=null;
        SetPreview();
        foreach(var pair in cards) {
            pair.Value.BorderBrush=pair.Key==selected?Purple:Paint("#EAE8F1");
        }
    }

    private UIElement Library()
    {
        var grid=new UniformGrid{Columns=2,VerticalAlignment=VerticalAlignment.Top};
        for(int i=0;i<models.Count;i++) {
            var m=models[i];
            var art=new Grid{Width=206,Height=236,Clip=new RectangleGeometry(new Rect(0,0,206,236),13,13),Background=Pastel(i)};
            var image=new Image{Source=images.GetValueOrDefault(m.Id),Height=505,Width=470,Stretch=Stretch.Uniform,
                HorizontalAlignment=HorizontalAlignment.Center,VerticalAlignment=VerticalAlignment.Top,Margin=new Thickness(-132,12,-132,-310)};
            RenderOptions.SetBitmapScalingMode(image,BitmapScalingMode.HighQuality);
            art.Children.Add(image);
            var tag=new Border{Child=Label(m.Kind,10,Paint("#514D68"),true),CornerRadius=new CornerRadius(7),Padding=new Thickness(8,4,8,4),
                Background=Paint("#EAFFFFFF"),HorizontalAlignment=HorizontalAlignment.Left,VerticalAlignment=VerticalAlignment.Top,Margin=new Thickness(11)};
            art.Children.Add(tag);
            if(m.Id==Current) {
                art.Children.Add(new Border{Background=Purple,CornerRadius=new CornerRadius(12),Child=Glyph("M2 7 L6 11 L14 3",13,Brushes.White),
                    HorizontalAlignment=HorizontalAlignment.Right,VerticalAlignment=VerticalAlignment.Top,Width=24,Height=24,Margin=new Thickness(11),ToolTip="On desktop"});
            }
            var baseLine=new DockPanel();
            if(m.Id==Current) {
                var live=Label("Active",11,Paint("#19765D"),true,new Thickness(7,0,0,0));
                DockPanel.SetDock(live,Dock.Right); baseLine.Children.Add(live);
            }
            baseLine.Children.Add(Label(m.Label,15,Ink,true));
            art.Children.Add(new Border{Background=Brushes.White,Height=50,Padding=new Thickness(13,0,13,0),Child=baseLine,VerticalAlignment=VerticalAlignment.Bottom});
            var card=new Border{Child=art,CornerRadius=new CornerRadius(15),BorderThickness=new Thickness(2)};
            cards[m.Id]=card;
            var b=Btn(card,()=>{ selected=m.Id;ShowHero(); });
            b.ToolTip=m.Source;
            b.Padding=new Thickness(0); b.Margin=new Thickness(0,0,0,9);
            b.HorizontalAlignment=i%2==0?HorizontalAlignment.Left:HorizontalAlignment.Right;
            b.MouseDoubleClick+=(_,_)=>{if(m.Id!=Current) {selected=m.Id; Apply(this,new RoutedEventArgs());}};
            grid.Children.Add(b);
            if(m.Id==selected && i>=4) b.Loaded+=(_,_)=>b.BringIntoView();
        }
        return Scroll(grid);
    }
    private void Sync()
    {
        updating=true;
        foreach(var p in switches) p.Value.IsChecked=(flags&p.Key)!=0;
        foreach(var p in modes) {
            p.Value.Foreground=mode==p.Key?Brushes.White:Grey;
            p.Value.Background=mode==p.Key?Purple:Paint("#F1EFF8");
        }
        if(slider!=null && !slider.IsMouseCaptureWithin) slider.Value=pixels;
        if(readout!=null) readout.Text=pixels+" px";
        updating=false;
    }
    private UIElement Behavior()
    {
        var view=new StackPanel();
        var basics=new StackPanel();
        basics.Children.Add(Label("Desktop mode",16,Ink,true));
        var strip=new UniformGrid {Rows=1,Margin=new Thickness(0,12,-7,15)};
        foreach(var (id,title) in new[]{(1,"Explore"),(2,"Chase cursor"),(10,"Stay here")}) {
            var b=Btn(title,()=>{mode=id;editAt=DateTime.UtcNow.AddMilliseconds(450);send(3,(uint)id);Sync();});
            b.Margin=new Thickness(0,0,7,0);b.Padding=new Thickness(4,9,4,9);strip.Children.Add(b);modes[id]=b;
        }
        basics.Children.Add(strip);
        var titleRow=new DockPanel();
        readout=Label("",13,Purple,true); DockPanel.SetDock(readout,Dock.Right);titleRow.Children.Add(readout);
        titleRow.Children.Add(Label("Model size",14,Ink,true));
        basics.Children.Add(titleRow);
        slider=new Slider{Minimum=240,Maximum=1400,Value=pixels,SmallChange=20,LargeChange=100,Margin=new Thickness(0,10,0,0),IsMoveToPointEnabled=true};
        slider.ValueChanged+=(_,_)=>{
            if(updating) return;
            pixels=(int)Math.Round(slider.Value);
            readout.Text=pixels+" px";
            editAt=DateTime.UtcNow.AddMilliseconds(600);send(5,(uint)pixels);
        };
        basics.Children.Add(slider);
        view.Children.Add(Box(basics));
        var rows=new StackPanel();
        foreach(var (bit,name,detail) in new[]{
            (2,"Spontaneous animations","Gesture and dance during free time"),
            (1,"Portal props","Take out items while exploring"),
            (16,"Playful pursuit","Start a cursor chase in Explore mode"),
            (32,"Greetings","Occasionally ask for attention"),
            (4,"Cursor gaze","Follow the pointer while idle"),
            (8,"Hair and accessories","Animate spring bones on supported rigs")}) {
            var row=new DockPanel{Height=51};
            var t=new ToggleButton{VerticalAlignment=VerticalAlignment.Center,ToolTip=name};
            switches[bit]=t;
            void Change(object sender,RoutedEventArgs e) {
                if(updating) return;
                flags=t.IsChecked==true?flags|bit:flags&~bit;
                editAt=DateTime.UtcNow.AddMilliseconds(500);send(4,(uint)flags);
            }
            t.Checked+=Change; t.Unchecked+=Change;
            DockPanel.SetDock(t,Dock.Right);row.Children.Add(t);
            var text=new StackPanel{VerticalAlignment=VerticalAlignment.Center};
            text.Children.Add(Label(name,14,Ink,true));text.Children.Add(Label(detail,12,Grey));
            row.Children.Add(text);rows.Children.Add(row);
        }
        var box=Box(rows);box.Padding=new Thickness(16,4,16,5);box.Margin=new Thickness(0,10,0,0);view.Children.Add(box);
        Sync(); return Scroll(view);
    }
    private UIElement Animations()
    {
        var view=new DockPanel();
        var bar=new DockPanel {Margin=new Thickness(0,0,4,12)};
        var stop=Btn("Stop",()=>{send(7,0);Note("Stopping animation…");});stop.Background=Paint("#EEECF8");
        var random=Btn("Surprise me",()=>send(7,1));random.Background=Purple;random.Foreground=Brushes.White;random.Margin=new Thickness(9,0,9,0);
        DockPanel.SetDock(stop,Dock.Right);bar.Children.Add(stop);
        DockPanel.SetDock(random,Dock.Right);bar.Children.Add(random);
        var search=new TextBox {Padding=new Thickness(34,7,8,7),VerticalContentAlignment=VerticalAlignment.Center,BorderThickness=new Thickness(0),Background=Brushes.Transparent,ToolTip="Search by name or group"};
        var field=new Grid();
        var outline=new Border{CornerRadius=new CornerRadius(11),BorderThickness=new Thickness(1),BorderBrush=Paint("#D9D6EB"),Background=Brushes.White};
        field.Children.Add(outline);
        search.GotKeyboardFocus+=(_,_)=>outline.BorderBrush=Purple;
        search.LostKeyboardFocus+=(_,_)=>outline.BorderBrush=Paint("#D9D6EB");
        var glass=Glyph("M12 12 L18 18 M14 8 A6 6 0 1 1 2 8 A6 6 0 1 1 14 8",15,Grey);
        glass.HorizontalAlignment=HorizontalAlignment.Left; glass.Margin=new Thickness(12,0,0,0);
        field.Children.Add(glass);
        field.Children.Add(search);
        var hint=Label("Search motions",13,Grey,false,new Thickness(36,0,0,0));hint.IsHitTestVisible=false;field.Children.Add(hint);
        bar.Children.Add(field);
        DockPanel.SetDock(bar,Dock.Top);view.Children.Add(bar);
        var list=new StackPanel();
        var scroll=Scroll(list);view.Children.Add(scroll);
        void Filter() {
            hint.Visibility=search.Text.Length>0?Visibility.Collapsed:Visibility.Visible;
            actions.Clear();list.Children.Clear();scroll.ScrollToTop();
            var results=motions.Where(c=>(c.Group+" "+c.Title).Contains(search.Text.Trim(),StringComparison.OrdinalIgnoreCase)).ToArray();
            CountText.Text=results.Length.ToString();
            if(results.Length==0) list.Children.Add(Label("No matching animations",14,Grey));
            foreach(var group in results.GroupBy(x=>x.Group)) {
                string detail=group.Key switch {
                    "Gait" or "Traversal" => "   ·   In place",
                    "Projector" or "Props" => "   ·   Poses only. Use Portal props for items.",
                    "Magic" or "Magic movement" => "   ·   Manual previews",
                    "Breakdance" => "   ·   Includes setup and recovery",
                    "Seated" => "   ·   Uses a window or chair",
                    _ => ""
                };
                list.Children.Add(Label(group.Key+detail,14,Purple,true,new Thickness(8,12,0,5)));
                foreach(var clip in group) {
                    var line=new StackPanel{Orientation=Orientation.Horizontal};
                    line.Children.Add(Glyph("M1 1 L10 7 L1 13 Z",12,Purple));
                    line.Children.Add(Label(clip.Title,14,Ink,false,new Thickness(13,0,0,0)));
                    var b=Btn(line,()=>{send(6,clip.Id);Note("Starting "+clip.Title+"…");});
                    actions[clip.Id]=b;
                    b.ToolTip=clip.Title;
                    if(clip.Id==clipIndex) b.Background=Paint("#E9E4FF");
                    b.HorizontalContentAlignment=HorizontalAlignment.Left;
                    list.Children.Add(b);
                }
            }
        }
        search.TextChanged+=(_,_)=>Filter(); Filter();
        return view;
    }
    private UIElement Props()
    {
        var list=new StackPanel();
        var groups=new (uint id,string name,string path)[]{
            (41,"Phone and selfie","M7 2 H17 Q19 2 19 4 V20 Q19 22 17 22 H7 Q5 22 5 20 V4 Q5 2 7 2 M10 18 H14"),
            (42,"Read a book","M12 6 Q8 3 2 4 V19 Q8 18 12 21 Q16 18 22 19 V4 Q16 3 12 6 V21"),
            (43,"Sip coffee","M3 8 H17 V14 Q17 20 10 20 Q3 20 3 14 Z M17 9 Q24 8 22 13 Q21 16 17 15 M7 2 V5 M12 2 V5"),
            (44,"Twirl an umbrella","M2 12 A10 9 0 0 1 22 12 Q17 10 12 12 Q7 10 2 12 M12 12 V20 Q11 24 8 21"),
            (45,"Play with a yo-yo","M3 2 Q16 2 13 11 M13 11 A6 6 0 1 0 13 23 A6 6 0 1 0 13 11 M11 17 H15"),
            (40,"Put item away","M2 10 L6 3 H18 L22 10 V21 H2 Z M2 10 H8 L10 14 H14 L16 10 H22")};
        foreach(var v in groups) {
            var line=new StackPanel{Orientation=Orientation.Horizontal};
            line.Children.Add(new Border{Child=Glyph(v.path,21,Purple),Width=40,Height=40,CornerRadius=new CornerRadius(12),Background=Paint("#EDE9FF")});
            line.Children.Add(Label(v.name,15,Ink,true,new Thickness(14,0,0,0)));
            var b=Btn(line,()=>{send(3,v.id);Note(v.id==40?"Putting item away…":v.name+" selected.");});
            b.HorizontalContentAlignment=HorizontalAlignment.Left;
            items[v.id]=b;
            b.Background=Paint("#F7F6FC"); b.Margin=new Thickness(0,0,0,10);b.Padding=new Thickness(15,14,15,14);
            list.Children.Add(b);
        }
        return Scroll(list);
    }
}
