# XFont | X F O N T | 2026-12-29
# @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com
"""Small layered and bitmap font fixtures with a common heart glyph."""
import struct
import zlib
from fontTools.colorLib.builder import buildCOLR, buildCPAL
from fontTools.ttLib import TTFont
from fontTools.ttLib.tables.otTables import PaintFormat
from fontTools.ttLib.tables.DefaultTable import DefaultTable


def png_tile():
    def chunk(name, data):
        return struct.pack(">I", len(data))+name+data+struct.pack(">I", zlib.crc32(name+data))

    red, blue = bytes((255,0,0,255)), bytes((0,0,255,128))
    data = (b"\0"+red*12+blue*12)*24
    header = struct.pack(">IIBBBBB", 24,24,8,6,0,0,0)
    return (b"\x89PNG\r\n\x1a\n"+chunk(b"IHDR",header)+
            chunk(b"IDAT",zlib.compress(data))+chunk(b"IEND",b""))


def make_color(directory, box):
    with TTFont(directory/"base.ttf", recalcTimestamp=False) as f:
        f["glyf"]["woman"]=box(0,0,300,600)
        f["glyf"]["laptop"]=box(300,0,300,600)
        f["hmtx"].metrics["laptop"]=(600,300)
        f["COLR"]=buildCOLR({"heart":[("woman",0),("laptop",1)],
                             "e":[("woman",0xFFFF)]}, version=0)
        f["CPAL"]=buildCPAL([[(1.,0.,0.,1.), (0.,0.,1.,0.5)],
                             [(0.,1.,0.,1.), (0.,0.,1.,0.5)]])
        f.save(directory/"layers.ttf")
        # An opaque -> half-transparent gradient and a translated foreground
        # glyph share a font with a plain outline. No platform fonts needed.
        f["glyf"]["woman"] = box(0,0,600,600)
        colors = {"Extend": 0, "ColorStop": [(0.,0,1.), (1.,1,1.)]}
        gradient = dict(Format=PaintFormat.PaintLinearGradient, ColorLine=colors,
                        x0=0,y0=0,x1=600,y1=0,x2=0,y2=600)
        fill = dict(Format=PaintFormat.PaintSolid, PaletteIndex=0xFFFF, Alpha=1.)
        def clip(paint):
            return dict(Format=PaintFormat.PaintGlyph, Glyph="woman", Paint=paint)
        translated = dict(Format=PaintFormat.PaintTranslate, dx=-200, dy=100, Paint=clip(fill))
        vertical = dict(gradient,x1=0,y1=600,x2=-600,y2=0)
        f["COLR"] = buildCOLR({"heart":clip(gradient), "e":translated,
                               "laptop":clip(vertical)}, version=1,
                              clipBoxes={"heart":(0,0,600,600), "e":(-200,100,400,700),
                                         "laptop":(0,0,600,600)})
        f.save(directory/"paint.ttf")
    with TTFont(directory/"base.ttf", recalcTimestamp=False) as f:
        # One 40 ppem strike, CBDT format 17, CBLC index subtable format 1.
        gid=f.getGlyphID("heart")
        png=png_tile()
        image=struct.pack(">BBbbBI",24,24,0,24,24,len(png))+png
        metrics=struct.pack(">bbBbbbbbbbbb",32,-8,24,1,0,0,0,0,24,0,0,0)
        strike=(struct.pack(">IIII",56,24,1,0)+metrics*2+
                struct.pack(">HHBBBb",gid,gid,40,40,32,1))
        index=struct.pack(">HHIHHIII",gid,gid,8,1,17,4,0,len(image))
        f["CBDT"]=DefaultTable("CBDT")
        f["CBDT"].data=struct.pack(">I",0x30000)+image
        f["CBLC"]=DefaultTable("CBLC")
        f["CBLC"].data=struct.pack(">II",0x30000,1)+strike+index
        f.save(directory/"bitmap.ttf")
