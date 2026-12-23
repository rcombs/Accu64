import unittest
try:
    from PIL import Image
except ImportError:
    Image=None
from tools.check_vi_capture import verify_image
from tools.check_vi_output import source_pixel


@unittest.skipUnless(Image,'Pillow is required for capture image tests')
class ViCaptureIdentity(unittest.TestCase):
    def chart(self,test_id=2704,profile=0):
        image=Image.new('RGB',(160,60))
        image.putdata([tuple((source_pixel(x,y,32,test_id=test_id,profile=profile)>>s)&255 for s in (24,16,8)) for y in range(60) for x in range(160)])
        return image

    def test_all_profiles_decode_after_scaling_and_offset(self):
        for test_id in range(2700,2708):
            for profile in range(16):
                canvas=Image.new('RGB',(360,280));canvas.paste(self.chart(test_id,profile).resize((320,240),Image.Resampling.NEAREST),(20,20))
                self.assertTrue(verify_image(canvas,test_id,profile,(20,20,340,260))['passed'])

    def test_placeholder_rejected(self):
        with self.assertRaisesRegex(ValueError,'placeholder'):verify_image(Image.new('RGBA',(1,1)),2704,0,(0,0,1,1))

    def test_stale_profile_rejected(self):
        with self.assertRaisesRegex(ValueError,'identity'):verify_image(self.chart(2704,3),2704,4,(0,0,160,60))

    def test_menu_like_black_frame_rejected(self):
        with self.assertRaises(ValueError):verify_image(Image.new('RGB',(160,60)),2704,0,(0,0,160,60))

    def test_invalid_geometry_rejected(self):
        with self.assertRaisesRegex(ValueError,'outside'):verify_image(self.chart(),2704,0,(-1,0,160,60))
