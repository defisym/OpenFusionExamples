package Application;

import Banks.CEffectParam;
import Banks.CImage;
import OpenGL.GLRenderer;
import _DeLib.NeoPicImage;
import _DeLib.NeoPicNative;
import _DeLib.NeoPicStorage;

/**
 * Read Fusion's package-private parameter table to detect later image-bank
 * assignments. NeoPic owns the extra CImages and never edits the bank.
 */
public final class NeoPicEffect {
    private static final class Sampler {
        final int[] size = new int[2];
        long token;
        int bankHandle;
        NeoPicImage image;
    }
    private CEffectEx owner;
    private Sampler[] samplers;

    public void detach(NeoPicStorage storage) {
        if (samplers == null) return;
        for (Sampler s : samplers) if (s != null && s.image != null) {
            storage.detach(s.image);
            s.image = null;
        }
    }

    public void sync(NeoPicStorage storage, long object, CEffectEx effect) {
        if (owner == null) return;
        if (owner != effect || effect.eParams == null || effect.nParams != samplers.length) {
            detach(storage);
            NeoPicNative.clearEffectImage(storage.handle, object, -1);
            owner = null;
            samplers = null;
            return;
        }
        boolean active = false;
        for (int i = 0; i < samplers.length; ++i) {
            Sampler s = samplers[i];
            if (s == null) continue;
            if (s.bankHandle != effect.eParams[i].img_handle) {
                storage.detach(s.image);
                samplers[i] = null;
                NeoPicNative.clearEffectImage(storage.handle, object, i);
            } else active = true;
        }
        if (!active) { owner = null; samplers = null; }
    }

    public boolean set(NeoPicStorage storage, long object, CEffectEx effect, long lib,
                       String file, String key, String name) {
        sync(storage, object, effect);
        if (effect == null || effect.getIndexShader() < 0 || effect.eParams == null
                || name == null || name.isEmpty() || lib == 0) return false;
        int i = effect.getParamIndex(name);
        if (i < 0 || effect.getParamType(i) != CEffectEx.EFFECTPARAM_SURFACE) return false;
        Sampler next = new Sampler();
        next.token = NeoPicNative.effectImage(storage.handle, object, storage, lib, i, file, key, next.size);
        if (next.token == 0) return false;
        if (owner == null) {
            owner = effect;
            samplers = new Sampler[effect.nParams];
        }
        next.bankHandle = effect.eParams[i].img_handle;
        Sampler previous = samplers[i];
        if (previous != null) {
            if (previous.token == next.token) next.image = previous.image;
            else storage.detach(previous.image);
        }
        samplers[i] = next;
        return true;
    }

    public void apply(NeoPicStorage storage, long object, int shader) {
        if (owner == null || shader < 0 || shader != owner.getIndexShader()) return;
        for (Sampler s : samplers) if (s != null)
            s.image = storage.bindSampler(s.image, object, s.token, s.size);

        // Fusion refreshes bank images before display. Rebuild the combined
        // order here, skipping empty parameters and reserving unit 0 for the sprite.
        GLRenderer renderer = GLRenderer.inst;
        renderer.renderFlush();
        renderer.setEffectShader(shader);
        try {
            int unit = 0;
            for (int i = 0; i < samplers.length; ++i) {
                CEffectParam param = owner.eParams[i];
                if (param.nValueType != CEffectEx.EFFECTPARAM_SURFACE) continue;
                Sampler s = samplers[i];
                CImage texture = null;
                if (s != null) texture = s.image.texture();
                else if (param.img_handle != -1)
                    texture = owner.app.imageBank.getImageFromHandle(param.img_handle);
                if (texture != null)
                    renderer.setSurfaceTextureRepeatAtIndex(texture, param.name, ++unit, true, false);
            }
        } finally {
            renderer.removeEffectShader();
        }
    }
}
