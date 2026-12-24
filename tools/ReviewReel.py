"""Make a local, silent chapter player for the before/after MotionReview captures."""
from pathlib import Path
import csv,json
import av
from ReviewDesktop import frame
import numpy as np

root=Path(__file__).resolve().parents[1]
base=root/'artifacts'
out=base/'review-after'
fps=24
chapters=[]
for edition in ['Before','After']:
    path=out/(edition.lower()+'.mp4')
    directory=root/'apps/Companion.Unreal/Saved'/('Review'+edition)
    with (base/('review-'+edition.lower())/'stats.csv').open(encoding='utf8') as f:
        stats=list(csv.DictReader(f))
    assert len(stats)==204
    total=0
    with av.open(str(path),'w',options={'movflags':'+faststart'}) as video:
        stream=video.add_stream('libx264',rate=fps)
        stream.width=stream.height=192
        stream.pix_fmt='yuv420p'
        stream.options={'crf':'15','preset':'veryfast','g':'24'}
        for i,row in enumerate(stats):
            if edition=='Before':chapters.append(dict(title=row['title'],group=row['group']))
            assert chapters[i]['title']==row['title'] and i==int(row['id'])
            r=np.memmap(directory/f'{i:03}.bgra',dtype='uint8',mode='r').reshape(-1,192,192,4)
            assert len(r)==int(row['frames']) and int(row['end'])<len(r)-1
            chapters[i][edition]=[total,len(r),int(row['start']),int(row['end'])]
            for j,a in enumerate(r):
                b=av.VideoFrame.from_ndarray(frame(a),format='bgr24')
                b.pts=total
                if j==0:b.pict_type=av.video.frame.PictureType.I
                total+=1
                for packet in stream.encode(b):video.mux(packet)
        for packet in stream.encode():video.mux(packet)
    with av.open(str(path)) as reader:
        assert len(reader.streams.audio)==0
        assert sum(1 for x in reader.decode(video=0))==total
    print(edition,total,'frames decoded',path.stat().st_size,'bytes',flush=True)
page=Path(__file__).with_name('ReviewPlayer.html').read_text(encoding='utf8')
(out/'index.html').write_text(page.replace('/*CHAPTERS*/[]',json.dumps(chapters).replace('<',r'\u003c')),encoding='utf8')
