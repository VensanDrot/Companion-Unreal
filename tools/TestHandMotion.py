"""Regression checks for the optional local hand tracks. Run python tools/TestHandMotion.py."""
from pathlib import Path
from struct import unpack_from
import unittest

import numpy as np

from BakeHands import CLIPS, bake, measure


class HandMotionTests(unittest.TestCase):
    def test_mirrored_flexion(self):
        # Both hands face +Z with the palm down. Bend past 90 degrees
        # cumulatively to catch folding the fingertip in the wrong direction.
        for side, sign in (('Right', 1), ('Left', -1)):
            base = side+'Hand'
            world = {base: np.zeros((1, 3))}
            for i, finger in enumerate(('Index', 'Middle', 'Ring', 'Pinky')):
                at = np.array([[sign*(1-i), 0., 5.]])
                world[base+finger+'1'] = at
                for j, angle in enumerate(np.radians([34., 99., 124.])):
                    at = at + np.array([[0., -np.sin(angle), np.cos(angle)]])
                    world[base+finger+str(j+2)] = at
            bends, _, normal = measure(world, side)
            np.testing.assert_allclose(normal, [[0., -1., 0.]], atol=1.e-6)
            np.testing.assert_allclose(bends[0], np.tile([34., 65., 25.], 4), atol=1.e-5)

    def test_local_tracks(self):
        folder = Path(__file__).resolve().parents[1]/'local'/'Mixamo'
        if not all((folder/(clip+'.zip')).exists() for clip in CLIPS):
            self.skipTest('Local Y Bot exports unavailable')
        data = bake(folder)
        self.assertEqual(data[:4], b'HND1')
        pos = 4
        for i in range(4):
            frames, = unpack_from('<I', data, pos)
            pos += 4
            count = frames*(32 if i<2 else 16)
            samples = np.frombuffer(data, '<f4', count, pos).reshape(frames, -1)
            if i<2:
                self.assertLess(np.max(np.abs(samples[0]-samples[-1])), 5.)
                if i==1:
                    self.assertTrue(np.all((samples[:, [12,28]]>.38) & (samples[:, [12,28]]<.75)))
            else:
                draw = samples[:, 12:14]
                self.assertTrue(np.all(np.diff(draw, axis=0)>=-1.e-5))
                self.assertLess(draw[0].max(), .10)
                self.assertGreater(draw[-1].min(), .97)
            pos += count*4
        self.assertEqual(len(data), pos)


if __name__ == '__main__':
    unittest.main()
