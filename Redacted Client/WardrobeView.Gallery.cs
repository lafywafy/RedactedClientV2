using System;
using System.Collections.Generic;
using Avalonia;
using Avalonia.Automation;
using Avalonia.Controls;
using Avalonia.Controls.Shapes;
using Avalonia.Layout;
using Avalonia.Media;
using Avalonia.Media.Imaging;

namespace Redacted_Client;

public partial class WardrobeView
{
    internal const int Columns = 3;

    // Reuse the forest silhouette without another bitmap or particle timer per card.
    private sealed class TreeLine : Control
    {
        public TreeLine() => RenderOptions.SetBitmapInterpolationMode(this, BitmapInterpolationMode.None);

        public override void Render(DrawingContext context)
        {
            double w = Bounds.Width, h = Bounds.Height;
            if (w <= 0 || h <= 0) return;
            DuskForest.DrawPines(context, new Rect(0, Math.Round(h * .38), w, Math.Ceiling(h * .62)));
        }
    }

    // Virtualize whole rows. Only the cards in the viewport and its buffer load textures.
    private sealed class GalleryRow : Grid
    {
        public GalleryRow(WardrobeView owner)
        {
            ColumnSpacing = 7;
            Margin = new Thickness(0, 0, 0, 8);
            for (int i = 0; i < Columns; i++)
            {
                ColumnDefinitions.Add(new ColumnDefinition(GridLength.Star));
                var tile = new Tile(owner);
                SetColumn(tile, i);
                Children.Add(tile);
            }
            DataContextChanged += (_, _) =>
            {
                var items = DataContext as Item[];
                for (int i = 0; i < Columns; i++)
                {
                    bool visible = items != null && i < items.Length;
                    Children[i].IsVisible = visible;
                    Children[i].DataContext = visible ? items![i] : null;
                }
            };
        }

        public void UpdateSelection()
        {
            foreach (Tile tile in Children) tile.UpdateSelection();
        }
    }

    private sealed class Tile : Button
    {
        protected override Type StyleKeyOverride => typeof(Button);
        private static readonly IBrush Highlight = Accent.BrushFor("#FF777D");
        private static readonly IBrush Muted = Brush.Parse("#ACB1BE");
        private readonly WardrobeView _owner;
        private readonly Viewbox _picture = new() { Margin = new Thickness(6, 9) };
        private readonly Thumbnail _thumbnail = new();
        private readonly TextBlock _title = new() { TextTrimming = TextTrimming.CharacterEllipsis,
            TextAlignment = TextAlignment.Center, FontWeight = FontWeight.Bold };
        private readonly TextBlock _source = new() { FontSize = 11, TextAlignment = TextAlignment.Center,
            TextTrimming = TextTrimming.CharacterEllipsis };
        private readonly Border _check = new()
        {
            Width = 19, Height = 19, Background = Accent.BrushFor("#FF353D"),
            VerticalAlignment = VerticalAlignment.Top, HorizontalAlignment = HorizontalAlignment.Right,
            Child = new PathIcon { Width = 12, Height = 10, Foreground = Brush.Parse("#0B0B12"),
                Data = Geometry.Parse("M0 5L2 3L5 6L11 0L13 2L5 10Z") }
        };

        public Tile(WardrobeView owner)
        {
            _owner = owner;
            Classes.Add("tile");
            var labels = new StackPanel
            {
                Background = Brush.Parse("#101117"), Spacing = 2,
                Children = { _title, _source }
            };
            _title.Margin = new Thickness(3, 5, 3, 0);
            _source.Margin = new Thickness(3, 0, 3, 6);
            Grid.SetRow(labels, 1);
            var shadow = new Ellipse { Fill = Brush.Parse("#90000000"), Height = 7, Width = 54,
                VerticalAlignment = VerticalAlignment.Bottom, Margin = new Thickness(0, 0, 0, 5) };
            Content = new Grid { RowDefinitions = new RowDefinitions("*,Auto"),
                Children = { new TreeLine { Opacity = .72 }, shadow, _picture, _check, labels } };
            DataContextChanged += (_, _) =>
            {
                if (DataContext is not Item item) { _picture.Child = null; return; }
                _title.Text = item.Name;
                ToolTip.SetTip(this, item.Name);
                var color = Color.Parse(item.Color);
                Background = new LinearGradientBrush
                {
                    StartPoint = RelativePoint.TopLeft,
                    EndPoint = new RelativePoint(0, 1, RelativeUnit.Relative),
                    GradientStops =
                    {
                        new GradientStop(Color.Parse("#11121B"), 0),
                        new GradientStop(Color.FromArgb(105, color.R, color.G, color.B), .46),
                        new GradientStop(Color.Parse("#101117"), .87)
                    }
                };
                UpdateSelection(newItem: true);
            };
            AttachedToVisualTree += (_, _) => { if (DataContext is Item item) LoadIcon(item); };
            Click += (_, _) =>
            {
                if (DataContext is not Item item) return;
                if (!owner._removing) owner.TryOn(item);
                else if (item.File != null) owner.MarkSkin(item.File);
            };
        }

        private async void LoadIcon(Item item)
        {
            var slot = _owner._slot;
            _picture.Child = Icon(slot);
            // Browsing account capes must not start any downloads.
            int[]? pixels = slot switch
            {
                Slot.Skin when item.File != null => await ReadThumbnailAsync(item.File),
                Slot.Skin => _owner.BuiltInSkin(item),
                Slot.Cape when item.Url == null => Fabric(slot, item.Color),
                Slot.Cape when _owner._preview.GetValueOrDefault(slot) is { } preview && preview.Item == item => preview.Texture,
                Slot.Cape when _owner._equipped.GetValueOrDefault(slot) is { } saved && saved.Item == item => saved.Texture,
                Slot.Cape when item.Url == _owner._session?.Appearance.Cape => _owner._avatar?.ProfileCape,
                _ => null
            };
            if (pixels == null || VisualRoot == null || !ReferenceEquals(DataContext, item)) return;
            _thumbnail.Show(pixels, slot == Slot.Cape);
            _picture.Child = _thumbnail;
        }

        public void UpdateSelection(bool newItem = false)
        {
            if (DataContext is not Item item) return;
            if (VisualRoot != null && (newItem || item.Source == "Minecraft profile")) LoadIcon(item);
            bool equipped = _owner.IsEquipped(item);
            _source.Text = equipped ? "Equipped" : item.Source;
            _source.Foreground = equipped ? Highlight : Muted;
            _check.IsVisible = _owner.IsSelected(item);
            Classes.Set("selected", _check.IsVisible);
            AutomationProperties.SetName(this, $"{item.Name}, {_source.Text}" + (_check.IsVisible ? ", selected" : ""));
        }
    }
}
