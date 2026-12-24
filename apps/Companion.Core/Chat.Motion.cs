using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Animation;

namespace Companion;

// Move the visual layer only. Text edits, keyboard focus and scroll content
// stay in their original controls when a transition is interrupted.
internal static class PanelMotion
{
    internal static void Glide(this Animatable target,DependencyProperty property,double to,bool smooth)
    {
        double from=(double)target.GetValue(property);
        target.BeginAnimation(property,null);
        target.SetValue(property,to);
        if(smooth && SystemParameters.ClientAreaAnimation && Math.Abs(from-to)>0.1)
            target.BeginAnimation(property,Ease(from,to,185));
    }
    private static DoubleAnimation Ease(double from,double to,int ms)=>new(from,to,TimeSpan.FromMilliseconds(ms)) {
        EasingFunction=new CubicEase {EasingMode=EasingMode.EaseOut},FillBehavior=FillBehavior.Stop
    };

    internal static void Reveal(this FrameworkElement page,double x,double y=0)
    {
        if(!SystemParameters.ClientAreaAnimation || !page.IsVisible) return;
        var move=page.RenderTransform as TranslateTransform;
        bool interrupted=move?.HasAnimatedProperties==true && Math.Abs(move.X)+Math.Abs(move.Y)>0.1;
        if(move==null || move.IsFrozen) page.RenderTransform=move=new TranslateTransform();
        move.BeginAnimation(TranslateTransform.XProperty,Ease(interrupted?move.X:x,0,165));
        move.BeginAnimation(TranslateTransform.YProperty,Ease(interrupted?move.Y:y,0,165));
        page.BeginAnimation(UIElement.OpacityProperty,Ease(interrupted?page.Opacity:0.56,1,135));
    }
}

public partial class Chat
{
    private void AnimateSwitch(object sender,RoutedEventArgs e)
    {
        if(!SystemParameters.ClientAreaAnimation || sender is not CheckBox box ||
           box.Template.FindName("Thumb",box) is not FrameworkElement thumb) return;
        double distance=box.IsChecked==true?-15:15;
        double carry=thumb.RenderTransform is TranslateTransform offset?offset.X:0;
        var slide=new TranslateTransform();
        thumb.RenderTransform=slide;
        slide.X=distance+carry;
        slide.Glide(TranslateTransform.XProperty,0,true);
    }
    private int activeTab=-1;
    private void SizeTabs(object sender,SizeChangedEventArgs e)=>AlignTabs(false);
    private void AlignTabs(bool animate)
    {
        if(activeTab<0 || TabStrip.ActualWidth<=0) return;
        double step=TabStrip.ActualWidth/TabStrip.Children.Count;
        TabPill.Width=Math.Max(0,step-4);
        PillOffset.Glide(TranslateTransform.XProperty,step*activeTab,animate);
    }
    private void MoveToTab(RadioButton tab)
    {
        int previous=activeTab;
        activeTab=TabStrip.Children.IndexOf(tab);
        bool animate=previous>=0 && previous!=activeTab && TabBody.IsVisible;
        AlignTabs(animate);
        if(animate) TabBody.Reveal(12*Math.Sign(activeTab-previous));
    }

    private bool DismissPicker()
    {
        foreach(var picker in new[]{ChatModelChoice,Options,LanguageChoice,WindowsList})
            if(picker.IsDropDownOpen) { picker.IsDropDownOpen=false; return true; }
        foreach(var box in new[]{SendChoice,ModelChoice,MoodChoice,Frequency,ScreenQuality})
            if(box.IsDropDownOpen) { box.IsDropDownOpen=false; return true; }
        return false;
    }
}
