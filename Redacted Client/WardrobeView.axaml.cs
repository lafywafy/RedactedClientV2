using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Threading;
using Avalonia;
using Avalonia.Automation;
using Avalonia.Controls;
using Avalonia.Controls.Presenters;
using Avalonia.Controls.Templates;
using Avalonia.Interactivity;
using Avalonia.Media;
using Avalonia.Media.Imaging;
using Avalonia.Platform;
using Avalonia.Platform.Storage;

namespace Redacted_Client;

public partial class WardrobeView : UserControl
{
    private enum Slot { Waist, Shoes, Back, Cape, Head, Nametag, Skin }
    private sealed record Item(string Name, string Source, string Color, Uri? Url = null, string? File = null)
    {
        internal int[]? Skin { get; init; }
    }
    private Item[] _inventory = [];
    internal int ResultCount { get; private set; }

    // Keep the enum values stable for outfits saved in cosmetics.json.
    private static readonly Slot[] CategoryOrder =
        [Slot.Skin, Slot.Cape, Slot.Head, Slot.Back, Slot.Waist, Slot.Shoes, Slot.Nametag];

    private static string TitleFor(Slot slot) => slot switch
    {
        Slot.Skin => "Skins",
        Slot.Cape => "Capes",
        Slot.Nametag => "Nametags",
        _ => slot.ToString()
    };

    private static readonly Bitmap Gear = LoadGear();
    private static readonly CroppedBitmap[] Icons = Enum.GetValues<Slot>()
        .Select(slot => new CroppedBitmap { Source = Gear, SourceRect = new PixelRect((int)slot * 16, 0, 16, 16) }).ToArray();

    private static Bitmap LoadGear()
    {
        using var stream = AssetLoader.Open(new Uri("avares://Redacted Client/Assets/gear.png"));
        return new Bitmap(stream);
    }

    private static readonly Item[] Mantles =
    [
        new("Ember mantle", "Starter", "#FF444C"),
        new("Glacier mantle", "Starter", "#56C2ED"),
        new("Sunset mantle", "Starter", "#F5B845")
    ];
    private Item? _chosenSkin;
    private Slot _slot = Slot.Skin;
    private MinecraftSession? _session;
    private PlayerPreview? _avatar;
    private CancellationTokenSource? _capeRequest;
    internal string SkinRoot { get; set; } = Path.Combine(
        Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Redacted Client", "Skins");
    internal string FolderFor(Guid? id) => Path.Combine(SkinRoot, id?.ToString("N") ?? "local");
    private string SkinFolder => FolderFor(_session?.Id);

    public WardrobeView()
    {
        InitializeComponent();
        Heading.Text = "Wardrobe";
        Items.ItemTemplate = new FuncDataTemplate<Item[]>((_, _) => new GalleryRow(this), supportsRecycling: true);
        foreach (var slot in CategoryOrder)
        {
            var button = new Button
            {
                Content = new StackPanel
                {
                    Spacing = 3,
                    Children =
                    {
                        Icon(slot),
                        new TextBlock { Text = TitleFor(slot), TextAlignment = TextAlignment.Center, Classes = { "categoryName" } }
                    }
                }
            };
            button.Classes.Add("category");
            ToolTip.SetTip(button, TitleFor(slot));
            AutomationProperties.SetName(button, TitleFor(slot));
            button.Click += (_, _) => SelectSlot(slot);
            Categories.Children.Add(button);
        }
        DetachedFromVisualTree += (_, _) => ClosePreview();
    }

    private static Image Icon(Slot slot)
    {
        var icon = new Image { Source = Icons[(int)slot], Width = 32, Height = 32 };
        RenderOptions.SetBitmapInterpolationMode(icon, BitmapInterpolationMode.None);
        return icon;
    }

    internal void Open(MinecraftSession? session, PlayerPreview avatar)
    {
        ClosePreview();
        _avatar = avatar;
        _session = session;
        Doll.BeginPreview(avatar);
        avatar.TextureLoaded += SyncAvatar;
        Reset();
        SelectSlot(Slot.Skin);
    }

    internal void ClosePreview()
    {
        LeaveSkinMode();
        _capeRequest?.Cancel();
        if (_avatar != null)
        {
            _avatar.TextureLoaded -= SyncAvatar;
            Doll.ReleasePreview();
        }
        _avatar = null;
        _session = null;
        _chosenSkin = null;
        _preview.Clear();
    }

    private void SyncAvatar()
    {
        if (_avatar == null) return;
        if (_chosenSkin == null)
        {
            Doll.Model.Skin = _avatar.Model.Skin;
            SetArms(_avatar.Model.Slim);
        }
        ApplyOutfit(_preview, Doll.Model, TagName, _avatar.ProfileCape);
        Doll.RefreshPreview();
        UpdateSelection();
    }

    private void Reset()
    {
        _capeRequest?.Cancel();
        _chosenSkin = null;
        _preview = new(_equipped);
        TagName.Text = _homeName?.Text ?? _session?.Name ?? "Steve";
        SyncAvatar();
    }

    private void RotateLeft(object? sender, RoutedEventArgs e) => Doll.Rotate(-45);
    private void RotateRight(object? sender, RoutedEventArgs e) => Doll.Rotate(45);

    private void ResetPreview(object? sender, RoutedEventArgs e)
    {
        Reset();
        SelectSlot(_slot);
    }

    private void SelectSlot(Slot slot)
    {
        if (slot != _slot && _capeRequest != null) _capeRequest.Cancel();
        LeaveSkinMode();
        _slot = slot;
        for (int i = 0; i < CategoryOrder.Length; i++)
        {
            var button = (Button)Categories.Children[i];
            button.Classes.Set("active", CategoryOrder[i] == slot);
        }
        SectionTitle.Text = TitleFor(slot);
        SkinOptions.IsVisible = Slim.IsVisible = slot == Slot.Skin;
        EmptyIcon.Source = Icons[(int)slot];
        Filter.PlaceholderText = $"Search {TitleFor(slot).ToLowerInvariant()}";
        Filter.Text = "";
        Doll.RefreshPreview(slot is Slot.Cape or Slot.Back);
        ListItems();
    }

    private IEnumerable<Item> Inventory()
    {
        if (_slot == Slot.Skin)
        {
            if (_session != null) yield return new(_session.Name, "Minecraft profile", "#E1E1EA");
            foreach (var skin in StarterSkins.Value) yield return skin;
            var folders = _session == null ? new[] { SkinFolder } : [SkinFolder, FolderFor(null)];
            foreach (string folder in folders.Where(Directory.Exists))
                foreach (var path in Directory.EnumerateFiles(folder, "*.png").Order(StringComparer.OrdinalIgnoreCase))
                    yield return new(Path.GetFileNameWithoutExtension(path), "Imported", "#B798F4", File: path);
            yield break;
        }
        if (_slot == Slot.Cape && _session != null)
            foreach (var cape in _session.Capes) yield return new(cape.Name, "Minecraft profile", "#D7D7E4", cape.Url);
        if (_slot == Slot.Cape)
            foreach (var mantle in Mantles) yield return mantle;
    }

    private void OnFilterChanged(object? sender, TextChangedEventArgs e)
    {
        if (_avatar != null && !_removing) FilterItems();
    }

    private void ShowInventoryNotice()
    {
        Notice.Text = _slot != Slot.Skin ? "Cosmetics appear on Home only."
            : _session == null ? "Skins apply to your Home preview."
            : "Equipping changes your public Minecraft Java skin.";
        if (_removing) Notice.Text = _inventory.Length == 0 ? "Equipped skins are protected."
            : "Select imported skins to move to the Recycle Bin.";
    }

    private bool IsEquipped(Item item)
    {
        if (_slot != Slot.Skin) return _equipped.GetValueOrDefault(_slot)?.Item == item;
        if (_avatar?.Equipped is not { } saved)
            return item.Source == (_session == null ? "Launcher skin" : "Minecraft profile");
        if (saved.Name != item.Name || item.Source == "Minecraft profile") return false;

        // A local PNG can have the same name as a starter. Compare against the saved
        // texture to distinguish them without opening the imported file again.
        var starter = Array.Find(StarterSkins.Value, skin => skin.Name == saved.Name);
        bool wearingStarter = starter != null && _avatar.Model.Skin.AsSpan().SequenceEqual(starter.Skin);
        return wearingStarter == (item.File == null);
    }

    private void UpdateSelection()
    {
        UpdateEquipButton();
        foreach (var container in Items.GetRealizedContainers())
            if (container is ContentPresenter { Child: GalleryRow row }) row.UpdateSelection();
    }

    private bool IsSelected(Item item) => _removing ? item.File != null && _marked.Contains(item.File)
        : _slot == Slot.Skin ? (_chosenSkin == null ? IsEquipped(item) : _chosenSkin == item)
        : _preview.GetValueOrDefault(_slot)?.Item == item;

    private void FilterItems()
    {
        ShowInventoryNotice();
        string search = Filter.Text?.Trim() ?? "";
        var results = search.Length == 0 ? _inventory :
            _inventory.Where(item => item.Name.Contains(search, StringComparison.OrdinalIgnoreCase)).ToArray();
        ResultCount = results.Length;
        Items.ItemsSource = results.Chunk(Columns).ToArray();
        ItemScroll.Offset = default;
        if (!_removing && search.Length == 0) RevealSelection();
        Total.Text = $"({ResultCount})";
        EmptyState.IsVisible = ResultCount == 0;
        if (EmptyState.IsVisible)
            EmptyMessage.Text = search.Length > 0 ? "No matches found" : _removing
                ? "No skins available to delete" : "No cosmetics in this category yet";
    }

    private void RevealSelection()
    {
        int index = Array.FindIndex(_inventory, IsSelected);
        if (index >= Columns) Items.ScrollIntoView(index / Columns);
    }

    private void ClearInventory()
    {
        EmptyState.IsVisible = SearchBar.IsVisible = false;
        Total.Text = "";
        ResultCount = 0;
        _inventory = [];
        Items.ItemsSource = null;
    }

    private void ListItems()
    {
        UpdateEquipButton();
        try
        {
            _inventory = Inventory().Where(item => !_removing || item.File != null && item.Name != _avatar?.Equipped?.Name).ToArray();
            SearchBar.IsVisible = !_removing && _inventory.Length > 0;
            FilterItems();
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            ClearInventory();
            Notice.Text = "Couldn’t read your local skins folder.";
        }
    }

    private void SetArms(bool slim)
    {
        Slim.IsEnabled = Doll.Model.Skin.Length == 4096;
        Slim.IsChecked = Doll.Model.Slim = Slim.IsEnabled && slim;
    }

    private void ChangeArms(object? sender, RoutedEventArgs e)
    {
        if (_avatar == null) return;
        Doll.Model.Slim = Slim.IsChecked == true;
        Doll.RefreshPreview();
        UpdateEquipButton();
    }

    private async void OnEquipSkin(object? sender, RoutedEventArgs e)
    {
        if (_avatar == null || !EquipSkin.IsEnabled) return;
        if (_slot != Slot.Skin) { EquipCosmetic(); return; }
        var avatar = _avatar;
        var account = _session;
        var folder = SkinFolder;
        var selected = _chosenSkin;
        bool uploaded = false;
        _uploading = true;
        UpdateEquipButton();
        try
        {
            string name = selected == null || selected.Source == "Minecraft profile"
                ? avatar.Equipped?.Name ?? "Steve" : selected.Name;
            var skin = EquippedSkin.Capture(name, Doll.Model);
            if (account != null)
            {
                Notice.Text = "Updating your Minecraft skin…";
                skin = await skin.UploadAsync(account, CancellationToken.None);
                uploaded = true;
            }
            skin.Save(folder);
            if ((TopLevel.GetTopLevel(avatar) as MainWindow)?.CurrentSkinId == account?.Id)
                avatar.Equip(skin);
            if (_avatar != avatar || _session?.Id != account?.Id || _slot != Slot.Skin) return;
            ListItems();
            Notice.Text = uploaded ? "Skin equipped. Restart Minecraft to see it in game."
                : "Skin equipped for your Home preview.";
        }
        catch (Exception ex)
        {
            if (_avatar != avatar || _session?.Id != account?.Id) return;
            Notice.Text = ex switch
            {
                _ when uploaded => "Minecraft updated, but the local skin could not be saved.",
                System.Net.Http.HttpRequestException or OperationCanceledException =>
                    "Minecraft couldn’t confirm the update. Check your connection and sign in again.",
                _ => "Couldn’t save the equipped skin. Check your skin folder."
            };
        }
        finally { _uploading = false; UpdateEquipButton(); }
    }

    private async void TryOn(Item item, int[]? imported = null)
    {
        var slot = _slot;
        var model = Doll.Model;
        if (slot is Slot.Back or Slot.Cape) _capeRequest?.Cancel();
        if (slot == Slot.Skin)
        {
            try
            {
                model.Skin = imported ?? (item.File != null ? ReadSkin(item.File).Pixels :
                    BuiltInSkin(item));
                SetArms(_avatar != null && model.Skin.AsSpan().SequenceEqual(_avatar.Model.Skin) ? _avatar.Model.Slim :
                    model.Skin.Length == 4096 && (model.Skin[20 * 64 + 54] >>> 24) == 0);
            }
            catch (Exception ex) when (ex is IOException or InvalidDataException or UnauthorizedAccessException or ArgumentException)
            {
                Notice.Text = "Couldn’t load that skin PNG.";
                return;
            }
            _chosenSkin = item;
        }
        else
        {
            if (_equipped.TryGetValue(slot, out var saved) && saved.Item == item)
                Put(_preview, slot, saved);
            else
            {
                int[]? texture = null;
                if (item.Url != null)
                {
                    using var request = new CancellationTokenSource();
                    _capeRequest = request;
                    UpdateEquipButton();
                    Notice.Text = "Loading cape…";
                    try { texture = await SkinTexture.LoadAsync(item.Url, true, request.Token); }
                    finally
                    {
                        if (_capeRequest == request) _capeRequest = null;
                        UpdateEquipButton();
                    }
                    if (request.IsCancellationRequested) return;
                    if (texture == null) { Notice.Text = "Couldn’t load this cape."; return; }
                }
                else if (slot != Slot.Nametag) texture = Fabric(slot, item.Color);
                Put(_preview, slot, new Cosmetic(item, texture));
            }
            ApplyOutfit(_preview, model, TagName, _avatar?.ProfileCape);
        }
        Doll.RefreshPreview();
        UpdateSelection();
        ShowInventoryNotice();
        Doll.Focus();
    }

    private static int[] Fabric(Slot slot, string color)
    {
        int accent = unchecked((int)Color.Parse(color).ToUInt32());
        int[] pixels = new int[64 * 32];
        for (int i = 0; i < pixels.Length; i++)
        {
            int x = i % 64, y = i / 64;
            bool trim = slot != Slot.Cape || y == 15 || x is 12 or 21 ||
                Math.Abs(2 * x - 33) + Math.Abs(2 * y - 15) is 6 or 8;
            pixels[i] = trim ? accent : unchecked((int)0xff262636);
        }
        return pixels;
    }

    private static readonly Lazy<Item[]> StarterSkins = new(() =>
    [
        new("Steve", "Launcher skin", "#50B9FD") { Skin = SkinTexture.Fallback },
        new("Briar", "Starter", "#4CE7B4") { Skin = LoadStarter("briar") },
        new("Solstice", "Starter", "#BB80FF") { Skin = LoadStarter("solstice") }
    ]);

    private static int[] LoadStarter(string name)
    {
        using var stream = AssetLoader.Open(new Uri($"avares://Redacted Client/Assets/{name}.png"));
        using var buffer = new MemoryStream();
        stream.CopyTo(buffer);
        return SkinTexture.Decode(buffer.ToArray()) ?? throw new InvalidDataException();
    }

    private int[] BuiltInSkin(Item item) => item.Skin ?? _avatar?.Model.Skin ?? SkinTexture.Fallback;

    private static (byte[] Png, int[] Pixels) ReadSkin(string path)
    {
        if (new FileInfo(path).Length > 1024 * 1024) throw new InvalidDataException();
        var png = File.ReadAllBytes(path);
        if (png.Length > 1024 * 1024) throw new InvalidDataException();
        return (png, SkinTexture.Decode(png) ?? throw new InvalidDataException());
    }

    private async void ImportSkin(object? sender, RoutedEventArgs e)
    {
        if (TopLevel.GetTopLevel(this) is not { } window) return;
        try
        {
            var files = await window.StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions
            {
                Title = "Import a Minecraft skin", FileTypeFilter = [new FilePickerFileType("Skin PNG") { Patterns = ["*.png"] }]
            });
            if (files.FirstOrDefault()?.TryGetLocalPath() is not { } source || _avatar == null) return;
            var skin = ReadSkin(source);
            SaveSkin(Path.GetFileNameWithoutExtension(source), skin.Png, skin.Pixels);
        }
        catch (InvalidDataException) { Notice.Text = "Choose a 64×64 or 64×32 Minecraft skin PNG under 1 MB."; }
        catch (Exception) { Notice.Text = "Couldn’t import the PNG. Check file access and try again."; }
    }
}
