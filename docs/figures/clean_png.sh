rsvg-convert logo.svg -o logo_tmp.png
magick logo_tmp.png -threshold 50% -fill "#0082FF" -opaque "black" -strip logo.png
