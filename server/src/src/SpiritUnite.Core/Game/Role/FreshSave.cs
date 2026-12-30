namespace SpiritUnite.Game.Role;

/// UNITE_SAVE=new: a second save that starts from nothing. Nothing is handed out (FullUnlock) and there are no tutorials.
public static class FreshSave
{
    public static bool IsOn { get; } = Environment.GetEnvironmentVariable("UNITE_SAVE") == "new";
}
