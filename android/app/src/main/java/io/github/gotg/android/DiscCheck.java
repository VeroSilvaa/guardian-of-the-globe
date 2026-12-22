package io.github.gotg.android;

import java.io.File;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.util.Locale;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** Le o nome do programa principal de uma ISO de PS2 (SYSTEM.CNF), por exemplo SLUS_216.61. */
final class DiscCheck {
    private static final int SECTOR = 2048;

    private DiscCheck() {}

    /** O nome, ou null quando o arquivo nao e uma ISO de PS2. */
    static String program(File iso) {
        try (RandomAccessFile f = new RandomAccessFile(iso, "r")) {
            byte[] sector = read(f, 16, SECTOR);
            if (!"CD001".equals(new String(sector, 1, 5, StandardCharsets.US_ASCII))) return null;
            byte[] root = read(f, le32(sector, 158), Math.min(le32(sector, 166), 64 * SECTOR));
            for (int at = 0; at < root.length;) {
                int length = root[at] & 0xFF;
                if (length == 0) {  // os registros nao atravessam setores
                    at = (at / SECTOR + 1) * SECTOR;
                    continue;
                }
                if (at + length > root.length || length < 34) return null;
                int name = root[at + 32] & 0xFF;
                if (33 + name > length) return null;
                if (new String(root, at + 33, name, StandardCharsets.US_ASCII).toUpperCase(Locale.ROOT).startsWith("SYSTEM.CNF")) {
                    byte[] text = read(f, le32(root, at + 2), Math.min(le32(root, at + 10), SECTOR));
                    Matcher m = Pattern.compile("(?i)BOOT2\\s*=\\s*cdrom0:[\\\\/]*([^;\\s]+)").matcher(new String(text, StandardCharsets.ISO_8859_1));
                    return m.find() ? m.group(1).toUpperCase(Locale.ROOT) : null;
                }
                at += length;
            }
            return null;
        } catch (IOException | RuntimeException e) {
            return null;
        }
    }

    private static byte[] read(RandomAccessFile f, int sector, int bytes) throws IOException {
        if (sector < 0 || bytes < 0) throw new IOException("registro invalido");
        byte[] out = new byte[bytes];
        f.seek((long) sector * SECTOR);
        f.readFully(out);
        return out;
    }

    private static int le32(byte[] b, int at) {
        return (b[at] & 0xFF) | (b[at + 1] & 0xFF) << 8 | (b[at + 2] & 0xFF) << 16 | (b[at + 3] & 0xFF) << 24;
    }
}
