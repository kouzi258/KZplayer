package com.qtmusic.mobile;

import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.util.Base64;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.security.KeyStore;
import java.security.GeneralSecurityException;
import java.util.Arrays;
import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;

/** JNI entry points. Key material is never serialized or backed up. */
public final class CredentialCipher {
    private static final String ALIAS = "com.qtmusic.mobile.credentials.v1";
    private static final byte VERSION = 1;
    private static final int IV_SIZE = 12;
    private static final int MAX_RECORD = 256 * 1024;

    private CredentialCipher() {}

    private static synchronized SecretKey key(boolean create) throws Exception {
        KeyStore store = KeyStore.getInstance("AndroidKeyStore");
        store.load(null);
        if (store.containsAlias(ALIAS)) return (SecretKey) store.getKey(ALIAS, null);
        if (!create) throw new GeneralSecurityException("Credential key unavailable");
        KeyGenerator generator = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore");
        generator.init(new KeyGenParameterSpec.Builder(ALIAS,
                KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
                .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
                .setKeySize(256)
                .setRandomizedEncryptionRequired(true)
                .build());
        return generator.generateKey();
    }

    public static boolean available() {
        try { return key(true) != null; }
        catch (Exception failure) { return false; }
    }

    public static String seal(String plainBase64, String context) {
        byte[] plain = null;
        try {
            plain = Base64.decode(plainBase64, Base64.NO_WRAP);
            if (plain.length == 0 || plain.length > MAX_RECORD || context.isEmpty()) return null;
            Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
            cipher.init(Cipher.ENCRYPT_MODE, key(true));
            cipher.updateAAD(context.getBytes(StandardCharsets.UTF_8));
            byte[] encrypted = cipher.doFinal(plain);
            byte[] iv = cipher.getIV();
            if (iv.length != IV_SIZE) return null;
            byte[] record = ByteBuffer.allocate(1 + IV_SIZE + encrypted.length)
                    .put(VERSION).put(iv).put(encrypted).array();
            return Base64.encodeToString(record, Base64.NO_WRAP);
        } catch (Exception failure) {
            return null;
        } finally {
            if (plain != null) Arrays.fill(plain, (byte) 0);
        }
    }

    public static String open(String recordBase64, String context) {
        byte[] plain = null;
        try {
            byte[] record = Base64.decode(recordBase64, Base64.NO_WRAP);
            if (record.length < 1 + IV_SIZE + 16 || record.length > MAX_RECORD + 64
                    || record[0] != VERSION || context.isEmpty()) return null;
            Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
            cipher.init(Cipher.DECRYPT_MODE, key(false),
                    new GCMParameterSpec(128, Arrays.copyOfRange(record, 1, 1 + IV_SIZE)));
            cipher.updateAAD(context.getBytes(StandardCharsets.UTF_8));
            plain = cipher.doFinal(record, 1 + IV_SIZE, record.length - 1 - IV_SIZE);
            return Base64.encodeToString(plain, Base64.NO_WRAP);
        } catch (Exception failure) {
            // A missing key, modified file, or different record context never returns plaintext.
            return null;
        } finally {
            if (plain != null) Arrays.fill(plain, (byte) 0);
        }
    }
}
