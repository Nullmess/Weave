package io.github.nullmess.weave;

import java.math.BigInteger;
import java.nio.charset.StandardCharsets;
import java.security.GeneralSecurityException;
import java.security.MessageDigest;
import java.security.SecureRandom;
import java.util.Arrays;
import javax.crypto.Cipher;
import javax.crypto.Mac;
import javax.crypto.spec.GCMParameterSpec;
import javax.crypto.spec.SecretKeySpec;

/** Remote text input for Flipper apps. The Flipper sends a one-use X25519
 * public key; the answer is sealed with X25519 + HKDF-SHA256 + AES-256-GCM so
 * the text never crosses the microSD in clear. Must match weave.c. */
final class RemoteInput {
    static final String VERB = "INPUT";
    static final class Prompt {
        final String id, app, text;
        final int kind, max;
        final byte[] flipperKey;
        Prompt(String id, String app, String text, int kind, int max, byte[] key) {
            this.id = id; this.app = app; this.text = text; this.kind = kind;
            this.max = max; this.flipperKey = key;
        }
        boolean secret() { return kind == 1; }
    }
    private static final SecureRandom RANDOM = new SecureRandom();
    private static final BigInteger P = BigInteger.ONE.shiftLeft(255).subtract(BigInteger.valueOf(19));
    private static final BigInteger A24 = BigInteger.valueOf(121665);

    /** Body: 1, kind, max, key[32], app length, app, prompt. */
    static Prompt parse(NetworkMailbox.Request request) {
        if(request == null || !VERB.equals(request.verb)) return null;
        byte[] b = request.data;
        if(b.length < 38 || b[0] != 1 || b[1] < 0 || b[1] > 1) return null;
        int max = b[2] & 0xff, alen = b[35] & 0xff;
        if(max < 1 || max > 128 || alen < 1 || alen > 63 || 36 + alen >= b.length) return null;
        int plen = b.length - 36 - alen;
        if(plen < 1 || plen > 48) return null;
        for(int i = 36; i < b.length; i++) if((b[i] & 0xff) < 0x20 || (b[i] & 0xff) > 0x7e) return null;
        return new Prompt(request.id,
            new String(b, 36, alen, StandardCharsets.US_ASCII),
            new String(b, 36 + alen, plen, StandardCharsets.US_ASCII),
            b[1], max, Arrays.copyOfRange(b, 3, 35));
    }

    /** Returns the WN2 reply data, or null when the text is invalid. */
    static byte[] seal(Prompt prompt, String text) throws GeneralSecurityException {
        byte[] plain = text.getBytes(StandardCharsets.UTF_8);
        if(plain.length < 1 || plain.length > prompt.max) return null;
        for(byte c : plain) if((c & 0xff) < 0x20 || (c & 0xff) > 0x7e) { Arrays.fill(plain, (byte) 0); return null; }
        byte[] secret = new byte[32], pub, shared = null, key = null;
        RANDOM.nextBytes(secret);
        try {
            pub = x25519(secret, basePoint());
            shared = x25519(secret, prompt.flipperKey);
            if(MessageDigest.isEqual(shared, new byte[32])) return null;
            byte[] salt = new byte[64];
            System.arraycopy(prompt.flipperKey, 0, salt, 0, 32);
            System.arraycopy(pub, 0, salt, 32, 32);
            key = hkdf(shared, salt, "Weave remote input v1".getBytes(StandardCharsets.US_ASCII));
            byte[] nonce = new byte[12];
            RANDOM.nextBytes(nonce);
            long id = Long.parseLong(prompt.id);
            byte[] aad = new byte[39];
            aad[0] = 'W'; aad[1] = 'I'; aad[2] = '1';
            for(int i = 0; i < 4; i++) aad[3 + i] = (byte) (id >> (8 * i));
            System.arraycopy(prompt.flipperKey, 0, aad, 7, 32);
            Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
            cipher.init(Cipher.ENCRYPT_MODE, new SecretKeySpec(key, "AES"), new GCMParameterSpec(128, nonce));
            cipher.updateAAD(aad);
            byte[] sealed = cipher.doFinal(plain); // ciphertext || tag
            byte[] out = new byte[1 + 32 + 12 + sealed.length];
            out[0] = 1;
            System.arraycopy(pub, 0, out, 1, 32);
            System.arraycopy(nonce, 0, out, 33, 12);
            System.arraycopy(sealed, 0, out, 45, sealed.length);
            return out;
        } finally {
            Arrays.fill(plain, (byte) 0); Arrays.fill(secret, (byte) 0);
            if(shared != null) Arrays.fill(shared, (byte) 0);
            if(key != null) Arrays.fill(key, (byte) 0);
        }
    }

    private static byte[] hkdf(byte[] ikm, byte[] salt, byte[] info) throws GeneralSecurityException {
        Mac mac = Mac.getInstance("HmacSHA256");
        mac.init(new SecretKeySpec(salt, "HmacSHA256"));
        byte[] prk = mac.doFinal(ikm);
        mac.init(new SecretKeySpec(prk, "HmacSHA256"));
        mac.update(info);
        mac.update((byte) 1);
        Arrays.fill(prk, (byte) 0);
        return mac.doFinal();
    }

    private static byte[] basePoint() { byte[] u = new byte[32]; u[0] = 9; return u; }

    private static BigInteger le(byte[] b) {
        byte[] r = new byte[b.length + 1];
        for(int i = 0; i < b.length; i++) r[b.length - i] = b[i];
        return new BigInteger(r);
    }
    private static byte[] toLe(BigInteger v) {
        byte[] out = new byte[32], be = v.toByteArray();
        for(int i = 0; i < be.length && i < 33; i++) {
            int j = be.length - 1 - i;
            if(i < 32) out[i] = be[j];
        }
        return out;
    }

    /** RFC 7748 X25519 (Montgomery ladder; BigInteger is fine for one-off use). */
    static byte[] x25519(byte[] scalar, byte[] point) {
        byte[] k = scalar.clone();
        k[0] &= (byte) 248; k[31] &= 127; k[31] |= 64;
        byte[] u = point.clone();
        u[31] &= 127;
        BigInteger x1 = le(u).mod(P), x2 = BigInteger.ONE, z2 = BigInteger.ZERO,
            x3 = x1, z3 = BigInteger.ONE;
        int swap = 0;
        BigInteger kk = le(k);
        for(int t = 254; t >= 0; t--) {
            int bit = kk.testBit(t) ? 1 : 0;
            swap ^= bit;
            if(swap == 1) { BigInteger s = x2; x2 = x3; x3 = s; s = z2; z2 = z3; z3 = s; }
            swap = bit;
            BigInteger a = x2.add(z2).mod(P), aa = a.multiply(a).mod(P);
            BigInteger b = x2.subtract(z2).mod(P), bb = b.multiply(b).mod(P);
            BigInteger e = aa.subtract(bb).mod(P);
            BigInteger c = x3.add(z3).mod(P), d = x3.subtract(z3).mod(P);
            BigInteger da = d.multiply(a).mod(P), cb = c.multiply(b).mod(P);
            x3 = da.add(cb).mod(P); x3 = x3.multiply(x3).mod(P);
            BigInteger diff = da.subtract(cb).mod(P);
            z3 = x1.multiply(diff.multiply(diff).mod(P)).mod(P);
            x2 = aa.multiply(bb).mod(P);
            z2 = e.multiply(aa.add(A24.multiply(e)).mod(P)).mod(P);
        }
        if(swap == 1) { BigInteger s = x2; x2 = x3; x3 = s; s = z2; z2 = z3; z3 = s; }
        return toLe(x2.multiply(z2.modPow(P.subtract(BigInteger.valueOf(2)), P)).mod(P));
    }
}
