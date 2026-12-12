package ofe.sdlprobe;

import android.app.Activity;
import android.content.Intent;
import android.opengl.GLSurfaceView;
import android.os.Bundle;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.FloatBuffer;
import javax.microedition.khronos.egl.EGLConfig;
import javax.microedition.khronos.opengles.GL10;
import static android.opengl.GLES20.*;
import Runtime.MMFRuntime;
import _DeLib.FFMpegPlayer;
import _DeLib.FFMpegTexture;
import _DeLib.MediaSource;
import _DeLib.VideoProbe;

/** Standalone viewer using the same JNI player, PCM output and texture copy as Fusion. */
public final class PlaybackActivity extends Activity implements GLSurfaceView.Renderer {
    private GLSurfaceView view;
    private TextView status;
    private CheckBox preferCodec, wait;
    private String selected = "asset://video.mp4";
    private static final class Request {
        final String path;
        final boolean hardware, wait;
        Request(String path, boolean hardware, boolean wait) {
            this.path = path;
            this.hardware = hardware;
            this.wait = wait;
        }
    }
    private volatile Request requested;
    private volatile boolean wantPlay = true;
    private boolean playing;
    // Playback and GL resources below belong to the renderer thread.
    private Request opened;
    private MediaSource source;
    private FFMpegTexture texture;
    private FFMpegPlayer player;
    private boolean codec, ended;
    private int program, vertices, width, height, screenWidth, screenHeight;
    private String backend;
    private void request() {
        requested = new Request(selected, preferCodec.isChecked(), wait.isChecked());
        status.setText("打开视频…");
    }
    @Override public void onCreate(Bundle saved) {
        super.onCreate(saved);
        MMFRuntime.inst = new MMFRuntime();
        VideoProbe.installRendererFixture();
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        view = new GLSurfaceView(this);
        layout.addView(view, new LinearLayout.LayoutParams(-1, 0, 1));
        status = new TextView(this);
        layout.addView(status);
        LinearLayout options = new LinearLayout(this);
        layout.addView(options);
        preferCodec = new CheckBox(this);
        preferCodec.setText("优先 MediaCodec");
        preferCodec.setChecked(true);
        options.addView(preferCodec);
        wait = new CheckBox(this);
        wait.setText("等待首帧");
        wait.setChecked(true);
        options.addView(wait);
        LinearLayout actions = new LinearLayout(this);
        layout.addView(actions);
        Button sample = new Button(this);
        sample.setText("播放示例");
        sample.setOnClickListener(v -> { selected = "asset://video.mp4"; request(); });
        actions.addView(sample);
        Button pick = new Button(this);
        pick.setText("选择视频");
        pick.setOnClickListener(v -> startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT)
            .addCategory(Intent.CATEGORY_OPENABLE).setType("video/*"), 1));
        actions.addView(pick);
        Button pause = new Button(this);
        pause.setText("暂停");
        pause.setOnClickListener(v -> {
            wantPlay = !wantPlay;
            pause.setText(wantPlay ? "暂停" : "继续");
        });
        actions.addView(pause);
        preferCodec.setOnCheckedChangeListener((button, checked) -> request());
        wait.setOnCheckedChangeListener((button, checked) -> request());
        request();
        view.setEGLContextClientVersion(2);
        view.setRenderer(this);
        setContentView(layout);
    }
    @Override protected void onActivityResult(int code, int result, Intent data) {
        super.onActivityResult(code, result, data);
        if (code == 1 && result == RESULT_OK && data != null && data.getData() != null) {
            selected = data.getData().toString();
            request();
        }
    }
    @Override protected void onPause() {
        view.queueEvent(this::closePlayback);
        view.onPause();
        super.onPause();
    }
    @Override protected void onResume() { super.onResume(); view.onResume(); }

    private void report(String message) {
        Request current = opened;
        runOnUiThread(() -> { if (requested == current) status.setText(message); });
    }
    private void closePlayback() {
        if (player != null) { player.close(); player = null; }
        if (texture != null) { texture.close(); texture = null; }
        if (source != null) { source.close(); source = null; }
    }
    private void open(Request next) throws Exception {
        closePlayback();
        opened = next;
        ended = false;
        source = MediaSource.open(this, next.path, "", false);
        texture = new FFMpegTexture();
        player = new FFMpegPlayer(this, source.path, next.hardware ? texture.decoderSurface() : null,
                                  0, "", "", false);
        player.start(0, true, next.wait);
        updateFrameInfo();
        playing = wantPlay;
        player.play(playing);
        report(playing ? backend : backend + " · 已暂停");
    }
    private void updateFrameInfo() {
        long[] info = player.info();
        width = (int)info[0];
        height = (int)info[1];
        codec = info[4] != 0;
        backend = (codec ? "MediaCodec · Surface/OES" : "FFmpeg 软件解码") + " · " + width + " × " + height;
        if (!codec && info[6] != 0) texture.copySoftware(player, width, height);
    }
    private static int shader(int type, String code) {
        int id = glCreateShader(type);
        glShaderSource(id, code);
        glCompileShader(id);
        int[] ok = new int[1];
        glGetShaderiv(id, GL_COMPILE_STATUS, ok, 0);
        if (ok[0] == 0) throw new IllegalStateException(glGetShaderInfoLog(id));
        return id;
    }
    @Override public void onSurfaceCreated(GL10 unused, EGLConfig config) {
        closePlayback();
        opened = null;
        int vs = shader(GL_VERTEX_SHADER, "attribute vec2 pos; varying vec2 uv; void main(){gl_Position=vec4(pos,0.,1.);uv=vec2(pos.x,-pos.y)*.5+.5;}");
        int fs = shader(GL_FRAGMENT_SHADER, "precision mediump float; varying vec2 uv; uniform sampler2D image; void main(){gl_FragColor=texture2D(image,uv);}");
        program = glCreateProgram();
        glAttachShader(program, vs);
        glAttachShader(program, fs);
        glBindAttribLocation(program, 0, "pos");
        glLinkProgram(program);
        glDeleteShader(vs);
        glDeleteShader(fs);
        int[] id = new int[1];
        glGetProgramiv(program, GL_LINK_STATUS, id, 0);
        if (id[0] == 0) throw new IllegalStateException(glGetProgramInfoLog(program));
        glGenBuffers(1, id, 0);
        vertices = id[0];
        FloatBuffer points = ByteBuffer.allocateDirect(32).order(ByteOrder.nativeOrder()).asFloatBuffer();
        points.put(new float[]{-1,-1, 1,-1, -1,1, 1,1}).position(0);
        glBindBuffer(GL_ARRAY_BUFFER, vertices);
        glBufferData(GL_ARRAY_BUFFER, 32, points, GL_STATIC_DRAW);
    }
    @Override public void onSurfaceChanged(GL10 unused, int w, int h) { screenWidth = w; screenHeight = h; }
    @Override public void onDrawFrame(GL10 unused) {
        glClear(GL_COLOR_BUFFER_BIT);
        try {
            Request next = requested;
            if (next != opened) open(next);
            if (player == null) return;
            if (!ended && playing != wantPlay) {
                playing = wantPlay;
                player.play(playing);
                report(playing ? backend : backend + " · 已暂停");
            }
            int state = ended ? 0 : player.tick(false);
            if (state == 1) updateFrameInfo();
            if (codec) texture.copyHardware(width, height);
            if (state == 2) {
                ended = true;
                player.play(false);
                report(backend + " · 播放完毕");
            }
            if (texture.texture() < 0) return;
            float scale = Math.min((float)screenWidth / width, (float)screenHeight / height);
            int w = Math.round(width * scale), h = Math.round(height * scale);
            glViewport((screenWidth - w) / 2, (screenHeight - h) / 2, w, h);
            glUseProgram(program);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, texture.texture());
            glBindBuffer(GL_ARRAY_BUFFER, vertices);
            glEnableVertexAttribArray(0);
            glVertexAttribPointer(0, 2, GL_FLOAT, false, 0, 0);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        } catch (Exception | LinkageError error) {
            android.util.Log.e("OFE.FFMpeg", "Playback failed", error);
            report("播放失败 · " + error);
            closePlayback();
        }
    }
}
