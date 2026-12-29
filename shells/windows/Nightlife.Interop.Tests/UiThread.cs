using System.Collections.Concurrent;

/// <summary>Runs async code the way the app's UI thread does: every continuation comes back to the starting thread, which owns the core context.</summary>
public static class UiThread
{
    private sealed class Queue : SynchronizationContext
    {
        public readonly BlockingCollection<(SendOrPostCallback, object?)> Work = [];
        public override void Post(SendOrPostCallback callback, object? state) => Work.Add((callback, state));
    }

    public static void Run(Func<Task> body)
    {
        var before = SynchronizationContext.Current;
        var queue = new Queue();
        SynchronizationContext.SetSynchronizationContext(queue);
        try
        {
            var task = body();
            task.ContinueWith(_ => queue.Work.CompleteAdding(), TaskScheduler.Default);
            foreach (var (callback, state) in queue.Work.GetConsumingEnumerable()) callback(state);
            task.GetAwaiter().GetResult();
        }
        finally { SynchronizationContext.SetSynchronizationContext(before); }
    }
}
