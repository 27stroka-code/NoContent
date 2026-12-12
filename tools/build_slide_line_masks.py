"""Build small reusable alpha masks for the slide-line blur variants."""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter

out=Path(__file__).resolve().parents[1]/'assets/textures'
for strength in (10,15,20,25):
    alpha=Image.new('L',(64,256))
    ImageDraw.Draw(alpha).rectangle((24,12,39,243),fill=255)
    alpha=alpha.filter(ImageFilter.GaussianBlur(64*strength/100))
    image=Image.new('RGBA',alpha.size,'white')
    image.putalpha(alpha)
    image.save(out/f'slide-line-blur-{strength}.png')
