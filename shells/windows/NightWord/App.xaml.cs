using Microsoft.UI.Xaml;

namespace NightWord;

public partial class App : Application
{
    private MainWindow? _window;

    public App()
    {
        InitializeComponent();
        // Every command reports its own errors. This is for what slips through: tell the user and keep the document open.
        UnhandledException += (_, e) =>
        {
            if (_window is null) return;
            e.Handled = true;
            _window.Report(e.Exception);
        };
    }

    protected override void OnLaunched(LaunchActivatedEventArgs args)
    {
        _window = new MainWindow();
        _window.Activate();
    }
}
