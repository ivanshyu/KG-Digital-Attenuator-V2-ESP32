"""Rasterize the 12 display glyphs from the LVGL 8.4 source distribution."""
from PIL import ImageFont

def generate(lvgl, dest):
    font = ImageFont.truetype(str(lvgl / "scripts/built_in_font/Montserrat-Medium.ttf"), 84)
    with (dest / "numerals.h").open("w") as out:
        print("#pragma once\nnamespace digits {", file=out)
        descriptors = []
        for i, char in enumerate("-.0123456789"):
            left, top, right, bottom = font.getbbox(char, anchor="ls")
            mask = bytes(font.getmask(char, mode="L"))
            assert len(mask) == (right-left)*(bottom-top)
            print(f"static const uint8_t pixels{i}[] = {{",file=out)
            for j in range(0, len(mask), 32):
                print(",".join(map(str, mask[j:j+32]))+",",file=out)
            print("};",file=out)
            descriptors.append(f"{{pixels{i},{round(font.getlength(char))},{right-left},{bottom-top},{left},{-bottom}}}")
        print("struct Glyph { const uint8_t *pixels; int advance,w,h,x,y; };", file=out)
        print("static const Glyph glyphs[] = {"+",\n".join(descriptors)+"};\n}", file=out)
