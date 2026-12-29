using Microsoft.UI;
using Microsoft.UI.Windowing;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Microsoft.Graphics.Canvas;
using Microsoft.Graphics.Canvas.Text;
using Nightlife.Interop;
using System.Runtime.InteropServices;
using Windows.Storage;
using Windows.Storage.Pickers;
using WinRT.Interop;

namespace NightWord;
public sealed partial class MainWindow : Window
{
    private readonly NightlifeContext _ctx = new();
    private NightlifeDocument? _doc;
    private DisplayList? _layout;
    private string? _path;
    private readonly CoreTextInput _ime;
    public MainWindow()
    {
        InitializeComponent();
        ExtendsContentIntoTitleBar = true;
        SetTitleBar(TitleRow);
        AppWindow.TitleBar.PreferredHeightOption = TitleBarHeightOption.Tall;
        _ime = new CoreTextInput(Root);
        Root.KeyDown += KeyDown;
        DocumentCanvas.SizeChanged += (_, _) => Relayout();
    }
    private void SetDoc(NightlifeDocument doc) { _doc?.Dispose(); _doc=doc; Refresh(); }
    private void Refresh() { if (_doc is null) return; _layout=_doc.Layout((uint)Math.Max(1000, DocumentCanvas.ActualWidth*1000/96*72)); var f=_doc.Fidelity; FidelityBanner.IsOpen=(f.unsupported?.Length??0)>0; DocumentCanvas.Invalidate(); }
    private void Relayout() => Refresh();
    private void DocumentCanvas_Draw(CanvasControl sender, CanvasDrawEventArgs args)
    {
        if (_layout?.lines is null) return;
        var scale=96f/72000f;
        foreach(var line in _layout.lines) foreach(var run in line.runs??[])
        {
            using var format=new CanvasTextFormat { FontFamily="Carlito", FontSize=run.size*scale, FontWeight=run.b!=0?Windows.UI.Text.FontWeights.Bold:Windows.UI.Text.FontWeights.Normal, FontStyle=run.i!=0?CanvasFontStyle.Italic:CanvasFontStyle.Normal };
            args.DrawingSession.DrawText(run.text??"", new Windows.Foundation.Point(run.x*scale,line.baseline*scale), Colors.Black, format);
        }
    }
    private async void File_Click(object sender,RoutedEventArgs e)
    {
        var dialog=new ContentDialog { Title="File", Content="New · Open · Save · Save As · Info", PrimaryButtonText="New", SecondaryButtonText="Open", CloseButtonText="Close", XamlRoot=Root.XamlRoot };
        var result=await dialog.ShowAsync(); if(result==ContentDialogResult.Primary){SetDoc(_ctx.NewDocument());_path=null;} else if(result==ContentDialogResult.Secondary) await OpenAsync();
    }
    private async Task OpenAsync(){var p=new FileOpenPicker(); InitializeWithWindow.Initialize(p,WindowNative.GetWindowHandle(this));p.FileTypeFilter.Add(".docx");var file=await p.PickSingleFileAsync();if(file is null)return;SetDoc(_ctx.OpenDocx(await FileIO.ReadBufferAsync(file).AsTask().ContinueWith(t=>t.Result.ToArray())));_path=file.Path;}
    private async Task SaveAsync(bool saveAs=false)
    {
        if(_doc is null)return; if(_doc.Fidelity.content_loss){var c=new ContentDialog{Title="Possible content loss",Content="Saving may remove unsupported document content. Continue?",PrimaryButtonText="Continue",CloseButtonText="Cancel",XamlRoot=Root.XamlRoot};if(await c.ShowAsync()!=ContentDialogResult.Primary)return;}
        StorageFile? file=null;if(!saveAs&&_path is not null)file=await StorageFile.GetFileFromPathAsync(_path);else{var p=new FileSavePicker();InitializeWithWindow.Initialize(p,WindowNative.GetWindowHandle(this));p.FileTypeChoices.Add("Document",new List<string>{".docx"});p.SuggestedFileName="Document";file=await p.PickSaveFileAsync();}if(file is null)return;
        var temp=await ApplicationData.Current.TemporaryFolder.CreateFileAsync(Guid.NewGuid()+".tmp",CreationCollisionOption.ReplaceExisting);await FileIO.WriteBytesAsync(temp,_doc.SaveDocx());await temp.MoveAndReplaceAsync(file);_path=file.Path;
    }
    private async void Undo_Click(object s,RoutedEventArgs e){_doc?.Undo();Refresh();} private async void Redo_Click(object s,RoutedEventArgs e){_doc?.Redo();Refresh();}
    private async void FidelityDetails_Click(InfoBar s,RoutedEventArgs e){if(_doc is null)return;var d=new ContentDialog{Title="Document fidelity",Content=string.Join("\n",_doc.Fidelity.unsupported?.Select(x=>$"{x.construct} ({x.handling})")??[]),CloseButtonText="Close",XamlRoot=Root.XamlRoot};await d.ShowAsync();}
    private void KeyDown(object sender,KeyRoutedEventArgs e)
    {
        if(_doc is null)return;var ctrl=Microsoft.UI.Input.InputKeyboardSource.GetKeyStateForCurrentThread(Windows.System.VirtualKey.Control).HasFlag(Windows.UI.Core.CoreVirtualKeyStates.Down);
        if(ctrl&&e.Key==Windows.System.VirtualKey.Z){_doc.Undo();Refresh();e.Handled=true;}else if(ctrl&&e.Key==Windows.System.VirtualKey.Y){_doc.Redo();Refresh();e.Handled=true;}
    }
    protected override void OnClosed(WindowEventArgs args){_doc?.Dispose();_ctx.Dispose();base.OnClosed(args);}
}

// TSF CoreTextEditContext host; committed text is sent to the bridge transactionally.
internal sealed class CoreTextInput
{
    private readonly CoreTextServicesManager _manager=CoreTextServicesManager.GetForCurrentView();
    private readonly CoreTextEditContext _context;
    public CoreTextInput(FrameworkElement element){_context=_manager.CreateEditContext();_context.InputScope=CoreTextInputScope.Text;_context.TextRequested+=(_,e)=>{e.Request.Text="";e.Request.Selection= new CoreTextRange(0,0);};_context.TextUpdating+=(_,e)=>{};_context.SelectionRequested+=(_,e)=>e.Request.Selection=new CoreTextRange(0,0);_context.FocusRemoved+=(_,_)=>{};element.GotFocus+=(_,_)=>_context.NotifyFocusEnter();}
}
