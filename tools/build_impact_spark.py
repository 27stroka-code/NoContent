"""Generate the white-hot core and warm translucent halo of an impact streak."""
import math
from pathlib import Path
from PIL import Image

image = Image.new('RGBA', (32, 128))
for y in range(image.height):
    along = (y + .5) / image.height
    taper = math.sin(math.pi * along) ** .45
    for x in range(image.width):
        across = abs((x + .5 - image.width / 2) / (image.width / 2))
        core = math.exp(-((across / max(.02, taper * .12)) ** 2))
        halo = math.exp(-((across / max(.04, taper * .48)) ** 2))
        alpha = min(1, core * .95 + halo * .24) * min(1, along * 12, (1 - along) * 12)
        hot = core / max(.001, core + halo * .2)
        image.putpixel((x, y), (255, int(140 + hot * 115), int(20 + hot * 230), round(alpha * 255)))

path = Path(__file__).resolve().parents[1] / 'assets/textures/impact-spark.png'
image.save(path)
print(path)
