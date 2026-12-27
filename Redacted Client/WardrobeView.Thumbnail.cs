using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Media;
using Avalonia.Media.Imaging;
using Avalonia.Platform;

namespace Redacted_Client;

public partial class WardrobeView
{
    // Sample the same texture coordinates as PlayerModel without allocating a second model.
    private sealed class Thumbnail : Control
    {
        private WriteableBitmap? _texture;
        private bool _cape;

        public Thumbnail()
        {
            RenderOptions.SetBitmapInterpolationMode(this, BitmapInterpolationMode.None);
            DetachedFromVisualTree += (_, _) => Clear();
        }

        private void Clear()
        {
            _texture?.Dispose();
            _texture = null;
            InvalidateVisual();
        }

        public void Show(int[] pixels, bool cape)
        {
            _cape = cape;
            Width = cape ? 24 : 16;
            Height = cape ? 38 : 32;
            Clear();
            var size = cape ? new PixelSize(10, 16) : new PixelSize(16, 64);
            _texture = new WriteableBitmap(size, new Vector(96, 96), PixelFormats.Bgra8888, AlphaFormat.Unpremul);
            using var buffer = _texture.Lock();
            if (cape)
            {
                for (int y = 0; y < 16; y++)
                    Marshal.Copy(pixels, (1 + y) * 64 + 12, buffer.Address + y * buffer.RowBytes, 10);
                return;
            }

            // Build the front view in two layers. Legacy arms and legs use mirrored UVs.
            var sprite = new int[16 * 64];
            bool legacy = pixels.Length == 2048;
            bool slim = !legacy && (pixels[20 * 64 + 54] >>> 24) == 0;
            int arm = slim ? 3 : 4;
            Copy(8, 8, 4, 0, 8, 8);
            Copy(40, 8, 4, 32, 8, 8);
            Copy(20, 20, 4, 8, 8, 12);
            Copy(44, 20, 4 - arm, 8, arm, 12);
            Copy(legacy ? 44 : 36, legacy ? 20 : 52, 12, 8, arm, 12, legacy);
            Copy(4, 20, 4, 20, 4, 12);
            Copy(legacy ? 4 : 20, legacy ? 20 : 52, 8, 20, 4, 12, legacy);
            if (!legacy)
            {
                Copy(20, 36, 4, 40, 8, 12);
                Copy(44, 36, 4 - arm, 40, arm, 12);
                Copy(52, 52, 12, 40, arm, 12);
                Copy(4, 36, 4, 52, 4, 12);
                Copy(4, 52, 8, 52, 4, 12);
            }
            for (int y = 0; y < 64; y++)
                Marshal.Copy(sprite, y * 16, buffer.Address + y * buffer.RowBytes, 16);

            void Copy(int u, int v, int x, int y, int width, int height, bool mirror = false)
            {
                for (int j = 0; j < height; j++)
                for (int i = 0; i < width; i++)
                    sprite[(y + j) * 16 + x + i] = pixels[(v + j) * 64 + u + (mirror ? width - 1 - i : i)];
            }
        }

        public override void Render(DrawingContext context)
        {
            if (_texture == null) return;
            var target = new Rect(Bounds.Size);
            if (_cape) context.DrawImage(_texture, target);
            else
            {
                context.DrawImage(_texture, new Rect(0, 0, 16, 32), target);
                context.DrawImage(_texture, new Rect(0, 32, 16, 32), target);
            }
        }
    }

    private static async Task<int[]?> ReadThumbnailAsync(string path)
    {
        try { return await Task.Run(() => ReadSkin(path).Pixels); }
        catch (Exception ex) when (ex is IOException or InvalidDataException or UnauthorizedAccessException or ArgumentException)
        {
            return null;
        }
    }
}
