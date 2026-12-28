package Extensions;

import Actions.CActExtension;
import Conditions.CCndExtension;
import Expressions.CValue;
import OpenGL.GLRenderer;
import android.opengl.EGL14;
import android.util.Pair;
import java.util.concurrent.*;
import java.util.concurrent.atomic.AtomicBoolean;
import RunLoop.CCreateObjectInfo;
import Runtime.MMFRuntime;
import Services.CBinaryFile;
import _DeLib.FFMpegPlayer;
import _DeLib.MediaSource;
import _DeLib.FFMpegStorage;
import _DeLib.FFMpegTexture;

/** Android Fusion runtime adapter. ACE numbers match FFMpeg/Main.cpp. */
public final class CRunFFMpeg extends CRunExtension {
    private FFMpegPlayer player;
    private MediaSource source;
    private FFMpegTexture texture = new FFMpegTexture();
    private String name = "", key = "", videoCodec = "", audioCodec = "";
    private int width, height, threads, volume = 100;
    private boolean stretch, autoPlay, loop, accurate, cache, wantedHardware, copyToTexture, mute;
    private boolean playing, finished, hidden, suspended;
    private static final ExecutorService OPENERS = Executors.newCachedThreadPool(
        r -> new Thread(r, "OFE.FFmpeg.Open"));
    private Future<Pair<FFMpegPlayer, MediaSource>> opening;
    private AtomicBoolean abandoned;
    private long request, openingPosition;
    private long pendingPosition = -1;
    private float tempo = 1;
    private final CValue result = new CValue(0);
    @Override public int getNumberOfConditions() { return 8; }
    @Override public boolean createRunObject(CBinaryFile file, CCreateObjectInfo cob, int version) {
        width = file.readUnsignedShort(); height = file.readUnsignedShort();
        file.readByte(); // Windows HWA surface preference; Android always uses the runtime renderer.
        stretch = file.readByte() != 0; autoPlay = file.readByte() != 0; loop = file.readByte() != 0;
        threads = Math.max(0, Math.min(16, file.readInt())); file.readInt();
        accurate = file.readByte() != 0; cache = file.readByte() != 0; file.skipBytes(2);
        file.readInt(); // Legacy device selection.
        mute = file.readByte() != 0;
        copyToTexture = file.readByte() != 0; file.readByte();
        wantedHardware = copyToTexture;
        ho.hoImgWidth = width; ho.hoImgHeight = height; return true;
    }
    // The worker owns both resources until get() hands them to the event thread.
    private void abandonOpening() {
        Future<Pair<FFMpegPlayer, MediaSource>> old = opening;
        if (old == null) return;
        opening = null;
        abandoned.set(true);
        FFMpegPlayer.cancelOpening(request);
        OPENERS.execute(() -> {
            try {
                Pair<FFMpegPlayer, MediaSource> result = old.get();
                try { result.first.close(); }
                finally { if (result.second != null) result.second.close(); }
            } catch (ExecutionException ignored) {
                // The worker cleaned up an unsuccessful or interrupted open.
            } catch (InterruptedException ex) { Thread.currentThread().interrupt(); }
        });
    }
    private void release() {
        abandonOpening();
        pendingPosition = -1;
        if (player != null) { player.close(); player = null; }
        texture.close();
        if (source != null) { source.close(); source = null; }
    }
    private void failure(Exception ex) { android.util.Log.e("OFE.FFMpeg", ex.getMessage(), ex); }
    private static boolean displayReady() {
        return GLRenderer.inst != null && !EGL14.EGL_NO_CONTEXT.equals(EGL14.eglGetCurrentContext());
    }
    private void open(String path, String password, long position) {
        release(); name = path; key = password; finished = hidden = false;
        playing = autoPlay;
        if (!displayReady()) { pendingPosition = position; return; }
        startPlayer(position);
    }
    private void startPlayer(long position) {
        openingPosition = position;
        final String path = name, password = key, video = videoCodec, audio = audioCodec;
        final int count = threads;
        final boolean silent = mute, precise = accurate, cached = cache;
        final boolean directHttps = !cached && password.isEmpty() && path.regionMatches(true, 0, "https://", 0, 8);
        final AtomicBoolean cancelled = abandoned = new AtomicBoolean();
        try {
            final long id = request = FFMpegPlayer.newOpenId();
            // Capture Fusion storage and create GLES objects only on their owner thread.
            android.content.Context context = MMFRuntime.inst.getApplicationContext();
            MediaSource.Resolver files = directHttps ? null : FFMpegStorage.get(rh, MMFRuntime.inst).files;
            android.view.Surface surface = wantedHardware ? texture.decoderSurface() : null;
            CountDownLatch first = texture.openingSignal();
            opening = OPENERS.submit(() -> {
                FFMpegPlayer next = null;
                MediaSource lease = null;
                FFMpegPlayer.beginOpening(id);
                try {
                    if (cancelled.get()) throw new CancellationException();
                    android.util.Log.d("OFE.FFMpeg", "Preparing #" + id);
                    boolean decrypt = !cached && !password.isEmpty();
                    if (path.startsWith("content://")) {
                        if (cached) lease = files.findCached(path, password);
                        next = lease == null
                            ? FFMpegPlayer.openContent(context, path, surface, count, video, audio, silent, password)
                            : new FFMpegPlayer(context, lease.path, surface, count, video, audio, silent);
                    } else if (directHttps) {
                        next = FFMpegPlayer.openHttps(context, path, surface, count, video, audio, silent);
                    } else {
                        lease = decrypt ? files.openFile(path, "") : files.open(path, password, cached);
                        next = new FFMpegPlayer(context, lease.path, surface, count, video, audio, silent, decrypt ? password : "");
                    }
                    if (cancelled.get()) throw new CancellationException();
                    next.start(position, precise);
                    if (next.info()[4] != 0) FFMpegTexture.awaitOpeningFrame(first);
                    android.util.Log.d("OFE.FFMpeg", "First frame ready #" + id);
                    return Pair.create(next, lease);
                } catch (Exception | Error ex) {
                    try { if (next != null) next.close(); }
                    finally { if (lease != null) lease.close(); }
                    throw ex;
                } finally { FFMpegPlayer.endOpening(id); }
            });
        } catch (Exception ex) { openFailed(ex); }
    }
    private void openFailed(Exception ex) {
        release(); playing = false; failure(ex); ho.generateEvent(5, 0);
    }
    private boolean finishOpening(boolean wait) {
        if (opening == null) return player != null;
        if (!wait && !opening.isDone()) return false;
        try {
            if (!opening.isDone()) android.util.Log.d("OFE.FFMpeg", "Waiting for first frame #" + request);
            Pair<FFMpegPlayer, MediaSource> result = opening.get();
            opening = null;
            player = result.first; source = result.second;
            player.volume(volume); player.tempo(tempo);
            if (displayReady() && texture.contextValid()) updateTexture();
            else { reinitDisplay(); return false; }
            player.suspend(suspended); player.play(playing);
            android.util.Log.d("OFE.FFMpeg", "Published #" + request);
            return true;
        } catch (Exception ex) {
            if (ex instanceof InterruptedException) Thread.currentThread().interrupt();
            openFailed(ex);
            return false;
        }
    }
    private void updateTexture() {
        if (player == null || pendingPosition >= 0 || !displayReady()) return;
        long[] info = player.info();
        int w = (int)info[0], h = (int)info[1];
        if (info[6] != 0) { if (info[4] != 0) texture.copyHardware(w, h); else texture.copySoftware(player, w, h); }
        ho.hoImgWidth = stretch ? width : w; ho.hoImgHeight = stretch ? height : h;
        ho.hoImgXSpot = ho.hoImgYSpot = 0;
    }
    @Override public int handleRunObject() {
        if (opening != null) {
            if (!displayReady() || suspended) return 0;
            return finishOpening(false) ? REFLAG_DISPLAY : 0;
        }
        if (player == null && pendingPosition < 0) return 0;
        try {
            if (!displayReady()) return 0;
            if (pendingPosition < 0 && !texture.contextValid()) reinitDisplay();
            if (pendingPosition >= 0) {
                if (suspended) return 0;
                long position = pendingPosition;
                release();
                startPlayer(position);
                return REFLAG_DISPLAY;
            }
            int state = player.tick(loop, accurate);
            if ((state & FFMpegPlayer.FRAME) != 0) { hidden = false; updateTexture(); }
            else if (player.info()[4] != 0) updateTexture(); // SurfaceTexture callbacks can arrive after the decode tick.
            if ((state & (FFMpegPlayer.END | FFMpegPlayer.LOOPED)) != 0 && !finished) {
                finished = (state & FFMpegPlayer.END) != 0;
                if (finished) { playing = false; player.play(false); }
                ho.generateEvent(4, 0); // All state committed before the reentrant Fusion event.
            }
            return REFLAG_DISPLAY;
        } catch (Exception ex) {
            failure(ex); release(); playing = false;
            return REFLAG_DISPLAY;
        }
    }
    private boolean currentTextureReady() {
        if (player == null || hidden || pendingPosition >= 0 || !displayReady() || !texture.contextValid()) return false;
        if (texture.texture() >= 0) return true;
        try {
            // MediaCodec may signal SurfaceTexture after the first frame was decoded.
            updateTexture();
            return texture.texture() >= 0;
        } catch (Exception ex) {
            failure(ex); release(); playing = false;
            return false;
        }
    }
    @Override public void displayRunObject() {
        if (!currentTextureReady()) return;
        float sx = stretch ? width / (float)texture.getWidth() : ho.roc.rcScaleX;
        float sy = stretch ? height / (float)texture.getHeight() : ho.roc.rcScaleY;
        GLRenderer.inst.renderScaledRotatedImage(texture.image(), true, ho.roc.rcAngle, sx, sy, 0, 0,
            ho.hoX - rh.rhWindowX, ho.hoY - rh.rhWindowY, texture.getWidth(), texture.getHeight(),
            ho.ros.rsEffectShader, ho.ros.rsEffect, ho.ros.rsEffectParam);
    }
    @Override public void reinitDisplay() {
        // Fusion can resume before its EGL context exists. Keep the old session
        // suspended until the first renderable tick or an explicit open/close.
        if (opening != null) {
            if (!texture.contextValid()) {
                abandonOpening();
                pendingPosition = openingPosition;
            }
            return;
        }
        if (player == null || pendingPosition >= 0) return;
        player.suspend(true);
        pendingPosition = Math.max(0L, player.info()[3]);
    }
    @Override public void pauseRunObject() { suspended = true; if (player != null) player.suspend(true); }
    @Override public void continueRunObject() { suspended = false; if (player != null && pendingPosition < 0) player.suspend(false); }
    @Override public void destroyRunObject(boolean fast) { release(); }
    @Override public boolean condition(int id, CCndExtension cnd) {
        if (id == 0 || id == 1 || id == 3 || id == 6) finishOpening(true);
        switch (id) {
            case 0: return player != null;
            case 1: return player != null && playing && !finished;
            case 2: return loop;
            case 3: return finished;
            case 4: case 5: return name.equals(cnd.getParamExpString(rh, 0));
            case 6: return player != null && player.info()[4] != 0;
            case 7: return wantedHardware;
            default: return false;
        }
    }
    private void seek(long ms, int flags) {
        if (pendingPosition >= 0) {
            pendingPosition = Math.max(0L, ms);
            finished = hidden = false;
            return;
        }
        if (!finishOpening(true)) return;
        boolean updated = player.seek(ms, flags, accurate);
        finished = hidden = false;
        if (updated) updateTexture();
    }
    @Override public void action(int id, CActExtension act) {
        try {
            switch (id) {
                case 0: open(act.getParamExpString(rh, 0), act.getParamExpString(rh, 1), 0); break;
                case 1: release(); playing = finished = false; break;
                case 2: playing = true; hidden = false; if (player != null) player.play(true); break;
                case 3: playing = false; if (player != null) player.play(false); break;
                case 4: volume = Math.max(0, Math.min(100, act.getParamExpression(rh, 0))); if (player != null) player.volume(volume); break;
                case 5: loop = act.getParamExpression(rh, 0) != 0; break;
                case 6: seek(act.getParamExpression(rh, 0), 1); break;
                case 7: seek(act.getParamExpression(rh, 0), act.getParamExpression(rh, 1)); break;
                case 8: threads = Math.max(0, Math.min(16, act.getParamExpression(rh, 0))); break;
                case 9: accurate = act.getParamExpression(rh, 0) != 0; break;
                case 10: {
                    String path = act.getParamExpString(rh, 0), password = act.getParamExpString(rh, 1);
                    if (cache) FFMpegStorage.get(rh, MMFRuntime.inst).files.cache(path, password); break;
                }
                case 11: { String path = act.getParamExpString(rh, 0); if (cache) FFMpegStorage.get(rh, MMFRuntime.inst).files.erase(path); break; }
                case 12: {
                    String path = act.getParamExpString(rh, 0), password = act.getParamExpString(rh, 1);
                    open(path, password, Math.max(0, act.getParamExpression(rh, 2))); break;
                }
                case 13: {
                    String device = act.getParamExpString(rh, 0);
                    wantedHardware = "mediacodec".equalsIgnoreCase(device); copyToTexture &= wantedHardware; break;
                }
                case 14: width = Math.max(0, act.getParamExpression(rh, 0)); height = Math.max(0, act.getParamExpression(rh, 1)); stretch = true;
                    ho.hoImgWidth = width; ho.hoImgHeight = height; break;
                case 15: {
                    float value = (float)act.getParamExpDouble(rh, 0);
                    if ((Float.isNaN(value) || Float.isInfinite(value)) || value <= 0 || value > 32) throw new IllegalArgumentException("Invalid playback tempo");
                    if (player != null) player.tempo(value); tempo = value; break;
                }
                case 16: mute = act.getParamExpression(rh, 0) != 0; break;
                case 17: videoCodec = act.getParamExpString(rh, 0); audioCodec = act.getParamExpString(rh, 1); break;
                case 18: if (!playing) hidden = true; break;
                case 19: copyToTexture = act.getParamExpression(rh, 0) != 0; wantedHardware = copyToTexture; break;
                default: break;
            }
        } catch (Exception ex) { failure(ex); }
    }
    @Override public CValue expression(int id) {
        if (id == 1 || id == 2 || id == 6 || id == 7 || id == 9 || id == 10) finishOpening(true);
        switch (id) {
            case 0: result.forceString(name); break;
            case 1: result.forceInt(player == null ? -1 : (int)player.info()[3]); break;
            case 2: result.forceInt(player == null ? -1 : (int)player.info()[2]); break;
            case 3: result.forceInt(volume); break;
            // Desktop cSurface* values have no Android Runtime counterpart. Consume parameters.
            case 4: ho.getExpParam().getInt(); result.forceInt(0); break;
            case 5: ho.getExpParam().getInt(); ho.getExpParam().getInt(); result.forceInt(0); break;
            case 6: result.forceInt(player != null ? 1 : 0); break;
            case 7: result.forceInt(player != null && playing && !finished ? 1 : 0); break;
            case 8: result.forceInt(loop ? 1 : 0); break;
            case 9: result.forceInt(finished ? 1 : 0); break;
            case 10: result.forceInt(player != null && player.info()[4] != 0 ? 1 : 0); break;
            case 11: result.forceString("mediacodec"); break;
            case 12: result.forceString(wantedHardware ? "mediacodec" : "none"); break;
            case 13: result.forceDouble(tempo); break;
            case 14: result.forceString(videoCodec); break;
            case 15: result.forceString(audioCodec); break;
            case 16: result.forceInt(threads); break;
            default: result.forceInt(0); break;
        }
        return result;
    }
}
