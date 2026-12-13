import importlib.util
from pathlib import Path
import struct,tempfile,unittest
from PIL import Image

MODULE=Path(__file__).resolve().parents[2]/'Tools'/'RadarLandmarks.py'
spec=importlib.util.spec_from_file_location('radar_landmarks',MODULE)
mod=importlib.util.module_from_spec(spec);spec.loader.exec_module(mod)

class ExileLandmarksTest(unittest.TestCase):
    def test_native_bounds_project_to_expected_location(self):
        data=bytearray(600);struct.pack_into('<I',data,0,20)
        struct.pack_into('<II',data,36,388,84);struct.pack_into('<II',data,220,472,38)
        name=b'\\e_field\\watch_t01\\watch_t01.R3E';data[390:390+len(name)]=name
        struct.pack_into('<H6f6h',data,472,0,1.,0.,0.,0.,0.,0.,-100,0,-100,100,100,100)
        with tempfile.TemporaryDirectory(dir=MODULE.parents[1]/'scratch') as d:
            p=Path(d)/'test.ebp';p.write_bytes(data);im=Image.new('RGBA',(201,201))
            self.assertEqual(mod.add_exile_footprints(im,p,(-1000,-1000,1000,1000)),1)
            self.assertEqual(im.getpixel((100,100)),(57,53,43,255));self.assertEqual(im.getpixel((5,5))[3],0)
    def test_invalid_section_rejected(self):
        data=bytearray(388);struct.pack_into('<I',data,0,20);struct.pack_into('<II',data,36,380,84)
        with tempfile.TemporaryDirectory(dir=MODULE.parents[1]/'scratch') as d:
            p=Path(d)/'bad.ebp';p.write_bytes(data)
            with self.assertRaises(ValueError):mod.add_exile_footprints(Image.new('RGBA',(32,32)),p,(-1,-1,1,1))

if __name__=='__main__':unittest.main()
