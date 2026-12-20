/*
 * Copyright 2026 Rodrigo Branco (BSDaemon)
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
package katanaplugin;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.channels.FileChannel;
import java.nio.charset.StandardCharsets;
import java.nio.file.Path;
import java.nio.file.StandardOpenOption;
import java.util.ArrayList;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Set;

/**
 * Builds the Katana shell scripts that the plugin runs, and reads the section
 * names of an ELF file. This class has no Ghidra dependencies so that it can be
 * tested on its own.
 */
public final class KatanaScripts {

	/**
	 * Sections returned by "dwarfscript compile", in the order of the array
	 * elements ($arr[0], $arr[1], $arr[2]).
	 */
	public static final List<String> COMPILED_SECTIONS =
		List.of(".eh_frame", ".eh_frame_hdr", ".gcc_except_table");

	/** Log lines that Katana prints when a command or a parse fails. */
	private static final List<String> FAILURE_MARKERS =
		List.of("Unable to execute command", "Unable to parse", "Cannot open shell input file");

	private KatanaScripts() {
	}

	/**
	 * Returns the path as a Katana string literal. Katana's lexer ends a string
	 * at a double quote and keeps a backslash before it, so a path that contains
	 * a double quote, a backslash or a line break cannot be quoted safely and is
	 * rejected.
	 *
	 * @param path the path to quote
	 * @return the quoted path
	 * @throws IllegalArgumentException if the path cannot be quoted safely
	 */
	public static String quote(Path path) {
		String s = path.toString();
		for (int i = 0; i < s.length(); i++) {
			char c = s.charAt(i);
			if (c == '"' || c == '\\' || c == '\n' || c == '\r') {
				throw new IllegalArgumentException(
					"Path contains a character Katana cannot quote: " + s);
			}
		}
		return "\"" + s + "\"";
	}

	/** Script for the Emit button: writes the .eh_frame of elf as Dwarfscript to dsOut. */
	public static String emitScript(Path elf, Path dsOut) {
		return "$elf = load " + quote(elf) + "\n" +
			"dwarfscript emit \".eh_frame\" $elf " + quote(dsOut) + "\n";
	}

	/**
	 * Script for the Replace button: compiles dsIn and replaces each compiled
	 * section that the target has, then saves the result to out.
	 *
	 * @param elf the ELF file to patch
	 * @param dsIn the Dwarfscript to compile
	 * @param targetSections the section names of elf
	 * @param out where to save the patched ELF file
	 * @return the script
	 * @throws IllegalArgumentException if a path cannot be quoted, or the target
	 *   has none of the compiled sections
	 */
	public static String replaceScript(Path elf, Path dsIn, Set<String> targetSections,
			Path out) {
		StringBuilder sb = new StringBuilder();
		sb.append("$elf = load ").append(quote(elf)).append('\n');
		sb.append("$arr = dwarfscript compile ").append(quote(dsIn)).append('\n');
		int replaced = 0;
		for (int i = 0; i < COMPILED_SECTIONS.size(); i++) {
			String name = COMPILED_SECTIONS.get(i);
			if (targetSections.contains(name)) {
				sb.append("replace section $elf \"").append(name).append("\" $arr[").append(i)
						.append("]\n");
				replaced++;
			}
		}
		if (replaced == 0) {
			throw new IllegalArgumentException("The ELF file has no .eh_frame, " +
				".eh_frame_hdr or .gcc_except_table section to replace");
		}
		sb.append("save $elf ").append(quote(out)).append('\n');
		return sb.toString();
	}

	/**
	 * Returns the name for an imported patched program: the program name,
	 * "-katana-" and the timestamp, with path separators replaced by "_" so
	 * that the name is a single file name.
	 */
	public static String importName(String programName, String timestamp) {
		String n = programName + "-katana-" + timestamp;
		return n.replace('/', '_').replace('\\', '_');
	}

	/** First line sent to an interactive Katana shell. */
	public static String shellPreload(Path elf) {
		return "$elf = load " + quote(elf) + "\n";
	}

	/**
	 * Returns the lines of a Katana log that report a failed command or parse.
	 * Katana builds that exit 0 after a failure still print these lines.
	 */
	public static List<String> failureLines(String log) {
		List<String> lines = new ArrayList<>();
		for (String line : log.split("\n")) {
			for (String marker : FAILURE_MARKERS) {
				if (line.contains(marker)) {
					lines.add(line);
					break;
				}
			}
		}
		return lines;
	}

	/**
	 * Reads the section names of an ELF file (32 or 64 bit, either byte order).
	 *
	 * @param elf the file
	 * @return the section names in file order
	 * @throws IOException if the file cannot be read or is not a well-formed ELF file
	 */
	public static Set<String> readSectionNames(Path elf) throws IOException {
		try (FileChannel ch = FileChannel.open(elf, StandardOpenOption.READ)) {
			long fileSize = ch.size();
			ByteBuffer ident = read(ch, 0, 16, fileSize, ByteOrder.LITTLE_ENDIAN);
			if (ident.getInt(0) != 0x464c457f) { // "\x7fELF" read little-endian
				throw new IOException("Not an ELF file: " + elf);
			}
			boolean is64;
			switch (ident.get(4)) {
				case 1 -> is64 = false;
				case 2 -> is64 = true;
				default -> throw new IOException("Unknown ELF class in " + elf);
			}
			ByteOrder order;
			switch (ident.get(5)) {
				case 1 -> order = ByteOrder.LITTLE_ENDIAN;
				case 2 -> order = ByteOrder.BIG_ENDIAN;
				default -> throw new IOException("Unknown ELF byte order in " + elf);
			}

			ByteBuffer eh = read(ch, 0, is64 ? 64 : 52, fileSize, order);
			long shoff = is64 ? eh.getLong(0x28) : Integer.toUnsignedLong(eh.getInt(0x20));
			int shentsize = Short.toUnsignedInt(eh.getShort(is64 ? 0x3a : 0x2e));
			long shnum = Short.toUnsignedInt(eh.getShort(is64 ? 0x3c : 0x30));
			long shstrndx = Short.toUnsignedInt(eh.getShort(is64 ? 0x3e : 0x32));
			Set<String> names = new LinkedHashSet<>();
			if (shoff == 0) {
				return names; // no section header table
			}
			int minEntSize = is64 ? 64 : 40;
			if (shentsize < minEntSize) {
				throw new IOException("Bad section header size in " + elf);
			}
			if (shnum == 0 || shstrndx == 0xffff) {
				// Extended numbering: the real values are in section header 0.
				ByteBuffer sh0 = read(ch, shoff, minEntSize, fileSize, order);
				if (shnum == 0) {
					shnum = is64 ? sh0.getLong(0x20) : Integer.toUnsignedLong(sh0.getInt(0x14));
				}
				if (shstrndx == 0xffff) {
					shstrndx = Integer.toUnsignedLong(sh0.getInt(is64 ? 0x28 : 0x18));
				}
			}
			if (shnum > 65536 * 16L || shstrndx >= shnum) {
				throw new IOException("Bad section count or string table index in " + elf);
			}

			long[] nameOff = new long[(int) shnum];
			long strOff = 0;
			long strSize = 0;
			for (int i = 0; i < shnum; i++) {
				ByteBuffer sh = read(ch, shoff + (long) i * shentsize, minEntSize, fileSize, order);
				nameOff[i] = Integer.toUnsignedLong(sh.getInt(0));
				if (i == shstrndx) {
					strOff = is64 ? sh.getLong(0x18) : Integer.toUnsignedLong(sh.getInt(0x10));
					strSize = is64 ? sh.getLong(0x20) : Integer.toUnsignedLong(sh.getInt(0x14));
				}
			}
			if (strSize <= 0 || strSize > Integer.MAX_VALUE) {
				throw new IOException("Bad section name table in " + elf);
			}
			byte[] strtab = new byte[(int) strSize];
			read(ch, strOff, (int) strSize, fileSize, order).get(0, strtab);
			for (long off : nameOff) {
				if (off >= strSize) {
					continue;
				}
				int end = (int) off;
				while (end < strtab.length && strtab[end] != 0) {
					end++;
				}
				if (end > off) {
					names.add(new String(strtab, (int) off, end - (int) off,
						StandardCharsets.ISO_8859_1));
				}
			}
			return names;
		}
	}

	private static ByteBuffer read(FileChannel ch, long offset, int length, long fileSize,
			ByteOrder order) throws IOException {
		if (offset < 0 || length < 0 || offset > fileSize || fileSize - offset < length) {
			throw new IOException("ELF structure lies outside the file");
		}
		ByteBuffer buf = ByteBuffer.allocate(length).order(order);
		while (buf.hasRemaining()) {
			if (ch.read(buf, offset + buf.position()) < 0) {
				throw new IOException("Unexpected end of file");
			}
		}
		return buf;
	}
}
