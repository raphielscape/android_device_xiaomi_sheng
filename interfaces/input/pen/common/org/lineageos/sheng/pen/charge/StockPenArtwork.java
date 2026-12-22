// OEM path geometry from the supplied Xiaomi Settings.apk; see stock-pen-art.json.
package org.lineageos.sheng.pen.charge;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.util.PathParser;
import android.view.View;

public final class StockPenArtwork extends View {
    private static final String[] PATHS = {"M6.16,19.382L3.62,20.734C3.424,20.838 3.182,20.802 3.025,20.645C2.868,20.489 2.831,20.248 2.935,20.052L4.28,17.502L6.16,19.382Z", "M17.925,2.517C18.373,2.305 18.893,2.306 19.34,2.518C19.597,2.64 19.833,2.876 20.305,3.348C20.777,3.82 21.013,4.057 21.135,4.314C21.348,4.761 21.349,5.281 21.137,5.728C21.015,5.985 20.781,6.22 20.312,6.69C17.501,9.509 12.003,15.017 10.822,16.175C9.092,17.87 8.355,18.216 8.319,18.232L8.32,18.233L7.002,18.934L4.725,16.658L5.422,15.336L5.421,15.335C5.429,15.318 5.769,14.571 7.479,12.831C8.631,11.659 14.143,6.156 16.963,3.343C17.433,2.874 17.668,2.639 17.925,2.517Z"};
    private final Paint paint=new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path[] paths=new Path[2];
    private final int color;
    public StockPenArtwork(Context context,int color) {
        super(context);this.color=color;
        for(int i=0;i<paths.length;i++) {
            paths[i]=PathParser.createPathFromPathData(PATHS[i]);
            paths[i].setFillType(Path.FillType.EVEN_ODD);
        }
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
    }
    @Override protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        float size=24;
        float scale=Math.min(getWidth()*.8f,getHeight()*.75f)/size;
        canvas.save();canvas.translate(getWidth()/2f,getHeight()/2f);
        canvas.scale(scale,scale);canvas.translate(-size/2,-size/2);
        paint.setColor(color);canvas.drawPath(paths[0],paint);
        canvas.drawPath(paths[1],paint);canvas.restore();
    }
}
