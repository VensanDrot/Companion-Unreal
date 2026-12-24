using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Controls.Primitives;

namespace Companion;

public partial class Studio
{
    // During VoiceSmoke, require a size echo and (if available) a VRM round trip
    // before playing back the synthetic expression sequence. Smoke mode skips saves.
    internal static void VerifyBridge(Bridge bridge,System.Diagnostics.Stopwatch timer)
    {
        uint original=0, alternate=0;
        bool started=false, returning=false, restored=false;
        bridge.Received=(cmd,_,id)=>{
            if(cmd==4) {
                started=true;
                original=id;
                var path=Path.Combine(GalleryPath,"library.tsv");
                if(File.Exists(path)) {
                    foreach(var line in File.ReadLines(path)) {
                        var f=line.Split('\t');
                        if(f.Length==4 && f[0]=="A" && f[2]=="VRM" && Convert.ToUInt32(f[1],16)!=id) {
                            alternate=Convert.ToUInt32(f[1],16);
                            break;
                        }
                    }
                }
                bridge.Post(4,62);
                bridge.Post(5,880);
                bridge.Post(3,10);
                if(alternate!=0) bridge.Post(1,alternate);
                else restored=true;
            } else if(started && !returning && id==alternate) {
                returning=true;
                bridge.Post(1,original);
            } else if(returning && id==original) restored=true;
        };
        bridge.PanelStatus=data=>{
            if(restored && data[0]==0x53 && data[2]==62 && data[3]==10 && BitConverter.ToUInt16(data,4)==880) timer.Start();
        };
    }

    internal static int Verify(string folder)
    {
        Directory.CreateDirectory(folder);
        string result=Path.Combine(folder,"studio-check.txt");
        try {
            _=new Application{ShutdownMode=ShutdownMode.OnExplicitShutdown};
            // Render a blank settings form without reading any saved keys.
            var sample=new Chat();
            sample.TitleText.Text="Settings";
            sample.VoiceTab.IsChecked=true;
            sample.Sub.Text="Settings on this PC";
            sample.Toggle.Content="Chat";
            sample.Talk.Visibility=Visibility.Collapsed;
            sample.Prefs.Visibility=Visibility.Visible;
            sample.Options.ItemsSource=new[]{new Voice("demo","Example voice")};
            sample.Options.SelectedIndex=0;
            sample.Options.Visibility=Visibility.Visible;
            sample.ModelChoice.SelectedIndex=0;
            sample.MoodChoice.SelectedIndex=6;
            sample.PreviewButton.BringIntoView();
            var form=(FrameworkElement)sample.Content;
            form.Measure(new Size(440,740));
            form.Arrange(new Rect(0,0,440,740));form.UpdateLayout();
            var preview=new RenderTargetBitmap(440,740,96,96,PixelFormats.Pbgra32);
            preview.Render(form);
            var image=new PngBitmapEncoder();
            image.Frames.Add(BitmapFrame.Create(preview));
            using(var file=File.Create(Path.Combine(folder,"voice-settings.png"))) image.Save(file);
            var events=new List<(byte,uint)>();
            var studio=new Studio((cmd,value)=>events.Add((cmd,value)));
            studio.ReadLibrary();
            if(studio.models.Count==0) throw new Exception("Missing catalog");
            var current=studio.models.First();
            string path=Path.Combine(GalleryPath,"../AvatarPath.txt");
            if(File.Exists(path)) {
                string asset=File.ReadAllText(path).Trim();
                foreach(var file in Directory.GetFiles(Path.GetDirectoryName(path)!,"Model_*.txt")) {
                    if(File.ReadAllText(file).Trim()!=asset || !File.Exists(Path.ChangeExtension(file,"label"))) continue;
                    string label=File.ReadAllText(Path.ChangeExtension(file,"label")).Trim();
                    current=studio.models.FirstOrDefault(m=>m.Source==label)??current;
                }
            }
            studio.Current=studio.selected=current.Id;
            studio.written=default;
            studio.Status([0x53,1,63,1,120,5,179,0]);
            studio.Refresh();
            foreach(var m in studio.models) if(!studio.images.ContainsKey(m.Id)) studio.TryImage(m.Id);
            var root=(FrameworkElement)studio.Content;
            foreach(int i in new[]{0,1,2,3}) {
                studio.noticeUntil=default;
                studio.Navigate(i);
                studio.Refresh();
                root.Measure(new Size(1056,682));
                root.Arrange(new Rect(0,0,1056,682));root.UpdateLayout();
                var picture=new RenderTargetBitmap(1056,682,96,96,PixelFormats.Pbgra32);
                picture.Render(root);
                var enc=new PngBitmapEncoder();
                enc.Frames.Add(BitmapFrame.Create(picture));
                using var stream=File.Create(Path.Combine(folder,$"page-{i}.png"));
                enc.Save(stream);
                if(i==0) {
                    var other=studio.models.FirstOrDefault(m=>m.Id!=studio.Current);
                    if(other!=null) {
                        ((Button)studio.cards[other.Id].Parent).RaiseEvent(new RoutedEventArgs(ButtonBase.ClickEvent));
                        if(events.Count!=0 || studio.selected!=other.Id || studio.selected==studio.Current || studio.Hero.Source!=studio.images[other.Id])
                            throw new Exception("Preview must not replace the desktop model");
                        studio.Apply(studio,new RoutedEventArgs());
                        if(!events.Contains((1,other.Id))) throw new Exception("Selection failed");
                        studio.changing=false;
                        studio.selected=studio.Current;
                        events.Clear();
                        byte[] packet=[0x45,1,1,0,0,0,0,0];
                        BitConverter.TryWriteBytes(packet.AsSpan(4),other.Id);
                        studio.Status(packet);
                        studio.Refresh();
                        if(studio.selected!=other.Id || studio.Current!=current.Id || events.Count!=0)
                            throw new Exception("Imported model must stay in preview");
                    }
                    studio.Import(studio,new RoutedEventArgs());
                    if(!events.Contains((2,0))) throw new Exception("Import failed");
                    studio.Status([0x45,1,3,0,0,0,0,0]);
                }
                if(i==2 && studio.motions.Count!=0) {
                    var search=FindControls<TextBox>(studio.Pages).Single();
                    search.Text="__no_such_clip__";
                    if(studio.CountText.Text!="0") throw new Exception("Motion filter did not clear results");
                    var clip=studio.motions[0];
                    search.Text=clip.Title;
                    root.UpdateLayout();
                    var button=FindControls<Button>(studio.Pages).First(b=>FindControls<TextBlock>(b).Any(t=>t.Text==clip.Title));
                    button.RaiseEvent(new RoutedEventArgs(ButtonBase.ClickEvent));
                    if(!events.Contains((6,clip.Id))) throw new Exception("Motion request failed");
                }
                if(i==3) {
                    events.Clear();
                    foreach(var btn in FindControls<Button>(studio.Pages)) btn.RaiseEvent(new RoutedEventArgs(ButtonBase.ClickEvent));
                    if(!events.SequenceEqual(new (byte,uint)[]{(3,41),(3,42),(3,43),(3,44),(3,45),(3,40)}))
                        throw new Exception("Portal prop requests failed");
                }
                if(i==1) {
                    if(FindControls<ScrollViewer>(studio.Pages).Any(v=>v.ScrollableHeight>0))
                        throw new Exception("Behavior page does not fit");
                    studio.switches[1].IsChecked=false;
                    if(events.Count(e=>e==(4,62))!=1) throw new Exception("Switch did not send exactly one change");
                    studio.slider!.Value=880;
                    studio.modes[10].RaiseEvent(new RoutedEventArgs(ButtonBase.ClickEvent));
                    if(!events.Contains((4,62)) || !events.Contains((5,880)) || !events.Contains((3,10)))
                        throw new Exception("Controls failed");
                }
            }
            if(studio.models.Count!=studio.images.Count) throw new Exception("Missing previews");
            studio.Navigate(0);
            var pages=new List<byte>();
            studio.ChatRequested=pages.Add;
            studio.ActivateModel.RaiseEvent(new RoutedEventArgs(ButtonBase.ClickEvent));
            studio.tabs[4].RaiseEvent(new RoutedEventArgs(ButtonBase.ClickEvent));
            studio.tabs[5].RaiseEvent(new RoutedEventArgs(ButtonBase.ClickEvent));
            if(!pages.SequenceEqual(new byte[]{1,1,2})) throw new Exception("Chat and settings routes failed");
            // Exercise the same save and reload with an isolated alias file.
            studio.aliasFolder=Path.GetFullPath(folder);
            studio.EditName.RaiseEvent(new RoutedEventArgs(ButtonBase.ClickEvent));
            studio.RenameBox.Text="Studio rename check";
            studio.EditName.RaiseEvent(new RoutedEventArgs(ButtonBase.ClickEvent));
            if(studio.HeroTitle.Text!="Studio rename check" || studio.RenameBox.Visibility!=Visibility.Collapsed)
                throw new Exception("Library rename failed");
            File.WriteAllText(result,$"PASS {studio.images.Count} previews, {studio.motions.Count} animations, preview, selection, import, behavior, resize, mode, search, motion, props, rename, chat and settings");
            return 0;
        } catch(Exception ex) { File.WriteAllText(result,ex.ToString()); return 1; }
    }
}
