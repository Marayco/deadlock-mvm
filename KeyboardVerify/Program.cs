using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using DeadlockMVM.Core.Services;
using DeadlockMVM.Launcher;
using DeadlockMVM.Launcher.ViewModels;
class Program {
[STAThread] static void Main() {
    var output = Path.Combine(Environment.CurrentDirectory,".local","keyboard-evidence"); Directory.CreateDirectory(output);
    var settings = new AppSettings(Path.Combine(output,"fixture-settings.json"));
    var vm = new MainViewModel(null!,null!,null!,null!,settings,null!);
    var window = new KeyboardBindingsWindow(vm);
    var surface = (FrameworkElement)window.Content; surface.Measure(new Size(1060,850)); surface.Arrange(new Rect(0,0,1060,850)); surface.UpdateLayout();
    IEnumerable<T> Find<T>(DependencyObject node) where T:DependencyObject { if(node is T t) yield return t; for(int i=0;i<VisualTreeHelper.GetChildrenCount(node);i++) foreach(var c in Find<T>(VisualTreeHelper.GetChild(node,i))) yield return c; }
    var combo = Find<ComboBox>(surface).First();
    if(combo.Items.Count != 36) throw new Exception("All 36 actions must be selectable");
    var keys = Find<Button>(surface).ToArray();
    Button Key(string label) => keys.First(b=>Equals(b.Content,label));
    combo.SelectedIndex = 0;
    Key("F12").RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
    if(vm.SmvmForwardHotkey != "F12") throw new Exception("Visual key assignment");
    combo.SelectedIndex = 1; Key("F12").RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
    if(vm.SmvmBackHotkey == "F12") throw new Exception("Conflict rejection");
    combo.SelectedIndex = 0; Key("Middle").RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
    if(vm.SmvmForwardHotkey != "F12") throw new Exception("Keyboard-only action rejects mouse");
    combo.SelectedIndex = 12; Key("Side 1").RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
    if(vm.SmvmAddHotkey != "Mouse4") throw new Exception("Visual mouse assignment");
    var loaded = new AppSettings(Path.Combine(output,"fixture-settings.json")); loaded.Load();
    if(loaded.SmvmForwardHotkey != "F12" || loaded.SmvmAddHotkey != "Mouse4") throw new Exception("Persisted assignments");
    surface.UpdateLayout();
    var bitmap = new RenderTargetBitmap(1060,850,96,96,PixelFormats.Pbgra32); bitmap.Render(surface);
    var encoder = new PngBitmapEncoder(); encoder.Frames.Add(BitmapFrame.Create(bitmap)); using(var f=File.Create(Path.Combine(output,"launcher-keyboard.png"))) encoder.Save(f);
    window.Close();
    Console.WriteLine("KeyboardVerify PASS: 36 actions, click assignment, mouse assignment, conflicts, keyboard-only rejection, persistence; WPF render saved.");
}}
