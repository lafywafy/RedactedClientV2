using System;
using System.Diagnostics;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Media;
using Avalonia.Media.Imaging;

namespace Redacted_Client;

public sealed class DuskForest : Panel
{
    private readonly record struct Mote(double X, double Y, double Phase, double Speed, int Size);

    private static readonly Bitmap Pines = LoadPines();
    private readonly LinearGradientBrush _sky = Sky(0, .25, .40, .55, .80, 1);
    private readonly LinearGradientBrush _clearing = Sky(0, .12, .25, .41, .56, 1);
    private bool _wardrobe;

    private static LinearGradientBrush Sky(params double[] offsets)
    {
        var sky = new LinearGradientBrush
        {
            StartPoint = RelativePoint.TopLeft,
            EndPoint = new RelativePoint(1, 0, RelativeUnit.Relative)
        };
        foreach (double offset in offsets) sky.GradientStops.Add(new GradientStop(default, offset));
        return sky;
    }

    internal void SetWardrobeView(bool visible)
    {
        if (_wardrobe == visible) return;
        _wardrobe = visible;
        _landscape.InvalidateVisual();
    }

    private readonly SolidColorBrush _moon = new();
    private readonly SolidColorBrush[] _light = [new(), new(), new()];

    // Both views use the same palette, with the brightest sky beside the player.
    internal IBrush ApplyPalette(string accent)
    {
        var (west, trees, valley, dusk, east, edge, moon) = accent switch
        {
            "Orange" => ("#151B2F", "#243351", "#393044", "#60343C", "#CA6030", "#883822", "#FFE2BE"),
            "Gold"   => ("#0E232A", "#1D4044", "#353735", "#574232", "#B58933", "#805422", "#FFF4C7"),
            "Green"  => ("#111A32", "#213357", "#20343F", "#1B4945", "#239666", "#146346", "#D5FFE6"),
            "Cyan"   => ("#221435", "#3B2861", "#2B304F", "#194761", "#188DAD", "#155B79", "#CCF9FF"),
            "Blue"   => ("#19142E", "#412654", "#292C4C", "#243D72", "#356ECC", "#1D438A", "#DAEBFF"),
            "Violet" => ("#081E2D", "#14415A", "#292E4B", "#422D68", "#854CCA", "#552E8A", "#F0DFFF"),
            "Pink"   => ("#171630", "#322860", "#382948", "#602851", "#C43889", "#85215E", "#FFE0F3"),
            _        => ("#240A10", "#55121D", "#39131C", "#71151C", "#D32A2E", "#88111B", "#FFDFD5")
        };
        SetColors(_sky, west, trees, valley, dusk, east, edge);
        SetColors(_clearing, west, trees, dusk, east, valley, west);
        static void SetColors(LinearGradientBrush sky, params string[] colors)
        {
            for (int i = 0; i < colors.Length; i++)
                sky.GradientStops[i].Color = Color.Parse(colors[i]);
        }
        _moon.Color = Color.Parse(moon);
        byte[] opacity = [13, 24, 60];
        for (int i = 0; i < opacity.Length; i++)
            _light[i].Color = Color.FromArgb(opacity[i], _moon.Color.R, _moon.Color.G, _moon.Color.B);
        _landscape.InvalidateVisual();

        return new LinearGradientBrush
        {
            StartPoint = _sky.StartPoint, EndPoint = _sky.EndPoint,
            GradientStops =
            {
                new GradientStop(accent == "Red" ? Color.Parse("#19090C") : Accent.Tint(Color.Parse("#091510")), 0),
                new GradientStop(Color.Parse("#101113"), .5),
                new GradientStop(accent == "Red" ? Color.Parse("#260C0E") : Accent.Tint(Color.Parse("#1C141A")), 1)
            }
        };
    }
    private static readonly IBrush[] Specks =
    [
        Accent.BrushFor("#48FFE5F2"), Accent.BrushFor("#72FFE5F2"), Accent.BrushFor("#9CFFE5F2")
    ];
    private readonly Mote[] _motes = new Mote[320];
    private readonly Stopwatch _clock = new();
    private readonly Layer _landscape, _particles;

    // Keep the large static image, sky and moon in their own retained drawing.
    private sealed class Layer(Action<DrawingContext> draw) : Control
    {
        public override void Render(DrawingContext context) => draw(context);
    }

    internal void SetAnimating(bool active)
    {
        if (active) _clock.Start();
        else _clock.Stop();
    }

    internal void AdvanceParticles() => _particles.InvalidateVisual();

    private static Bitmap LoadPines()
    {
        using var stream = typeof(DuskForest).Assembly.GetManifestResourceStream("dusk-pines.png")!;
        return new Bitmap(stream);
    }

    public DuskForest()
    {
        RenderOptions.SetBitmapInterpolationMode(this, BitmapInterpolationMode.None);
        var random = new Random(507);
        for (int i = 0; i < _motes.Length; i++)
            _motes[i] = new Mote(random.NextDouble(), random.NextDouble(), random.NextDouble() * Math.Tau,
                3 + random.NextDouble() * 6, random.Next(2, 5));

        Children.Add(_landscape = new Layer(DrawLandscape));
        Children.Add(_particles = new Layer(DrawParticles));
    }

    private void DrawLandscape(DrawingContext context)
    {
        double width = Bounds.Width, height = Bounds.Height;
        if (width <= 0 || height <= 0) return;
        var area = new Rect(Bounds.Size);
        context.FillRectangle(_wardrobe ? _clearing : _sky, area);

        // Draw behind the treetops. Size from both axes to keep the moon square on wide screens.
        double unit = Math.Min(width / 1000, height / 544);
        double x = Math.Round(width * (_wardrobe ? .397 : .712)), y = Math.Round(height * .167);
        Rect Square(double size)
        {
            double radius = Math.Round(size * unit / 2);
            return new Rect(x - radius, y - radius, 2 * radius, 2 * radius);
        }
        context.FillRectangle(_light[0], Square(78));
        context.FillRectangle(_light[1], Square(68));
        context.FillRectangle(_light[2], Square(58));
        context.FillRectangle(_moon, Square(46));
        DrawPines(context, area);
        if (_wardrobe) DrawClearing(context, width, height, unit);
    }

    internal static void DrawPines(DrawingContext context, Rect area) => context.DrawImage(Pines, area);

    // The clearing is part of the retained landscape. Snap both edges of each
    // block to the same grid so resizing never opens seams in the ground.
    private void DrawClearing(DrawingContext context, double width, double height, double unit)
    {
        var soil = Accent.BrushFor("#120F10");
        var rock = Accent.BrushFor("#211619");
        var turf = Accent.BrushFor("#522329");
        var shade = Accent.BrushFor("#34191D");
        var light = Accent.BrushFor("#AB4146");
        var bloom = Accent.BrushFor("#FF6661");
        double step = 5 * unit;
        double origin = height * .76;
        int left = (int)Math.Ceiling(width * .25 / step);
        int right = (int)Math.Ceiling(width * .75 / step);
        double X(int column) => Math.Round(width * .25 + column * step);
        double Y(int row) => Math.Round(origin + row * step);
        void Block(IBrush brush, int x, int y, int w, int h) =>
            context.FillRectangle(brush, new Rect(X(x), Y(y), X(x + w) - X(x), Y(y + h) - Y(y)));

        context.FillRectangle(soil, new Rect(0, Y(-1), width, height - Y(-1)));
        var random = new Random(322);
        for (int x = -left; x < right; x += 2)
        {
            int distance = Math.Abs(x);
            int y = distance < 25 ? -2 : distance < 34 ? -1 : distance < 44 ? -3 : -5;
            Block(rock, x, y, 2, random.Next(8, 15));
            Block(shade, x, y, 2, random.Next(6, 9));
            Block(turf, x, y, 2, random.Next(3, 6));
            Block(random.Next(3) == 0 ? turf : light, x, y, 2, 1);
            if (random.Next(3) == 0) Block(light, x, y + 2, 2, 1);
            if (distance < 19 || random.Next(3) == 0) continue;
            int blade = random.Next(1, 5);
            Block(turf, x, y - blade, 1, blade);
            Block(light, x, y - blade, 1, 1);
            Block(shade, x + 1, y - 1, 1, 2);
        }

        void Mushroom(int x, int y)
        {
            Block(_light[0], x - 5, y - 5, 11, 10);
            Block(_light[1], x - 3, y - 3, 7, 6);
            Block(light, x, y + 1, 1, 3);
            Block(bloom, x - 2, y, 5, 2);
            Block(bloom, x - 1, y - 1, 3, 1);
            Block(_moon, x - 1, y, 1, 1);
            Block(_moon, x + 1, y - 1, 1, 1);
        }
        Mushroom(-39, -7);
        Mushroom(-32, -5);
        Mushroom(38, -7);
    }

    private void DrawParticles(DrawingContext context)
    {
        double width = Bounds.Width, height = Bounds.Height;
        double time = _clock.Elapsed.TotalSeconds;
        int count = Math.Clamp((int)(width * height / 3750), 16, _motes.Length);
        for (int i = 0; i < count; i++)
        {
            var mote = _motes[i];
            double px = mote.X * width + 7 * Math.Sin(time * .35 + mote.Phase);
            double py = (mote.Y * (height + 8) + time * mote.Speed) % (height + 8) - 4;
            context.FillRectangle(Specks[mote.Size - 2], new Rect(Math.Round(px), Math.Round(py), mote.Size, mote.Size));
        }
    }
}
