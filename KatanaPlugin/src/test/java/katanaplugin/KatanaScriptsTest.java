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

import static org.junit.Assert.*;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;
import java.util.Set;

import org.junit.Test;

public class KatanaScriptsTest {

	@Test
	public void quoteAcceptsPlainPath() {
		assertEquals("\"/tmp/katana_gh_1/input.elf\"",
			KatanaScripts.quote(Path.of("/tmp/katana_gh_1/input.elf")));
	}

	@Test
	public void quoteRejectsCharactersKatanaCannotQuote() {
		for (String bad : List.of("/tmp/a\"b", "/tmp/a\\b", "/tmp/a\nb", "/tmp/a\rb",
			"/tmp/foo\"; ! id > kpwned #")) {
			try {
				KatanaScripts.quote(Path.of(bad));
				fail("accepted " + bad);
			}
			catch (IllegalArgumentException expected) {
				// expected
			}
		}
	}

	@Test
	public void emitScriptText() {
		assertEquals("$elf = load \"/w/input.elf\"\n" +
			"dwarfscript emit \".eh_frame\" $elf \"/w/eh_frame.ds\"\n",
			KatanaScripts.emitScript(Path.of("/w/input.elf"), Path.of("/w/eh_frame.ds")));
	}

	@Test
	public void replaceScriptWithAllSections() {
		String s = KatanaScripts.replaceScript(Path.of("/w/input.elf"), Path.of("/w/e.ds"),
			Set.of(".text", ".eh_frame", ".eh_frame_hdr", ".gcc_except_table"),
			Path.of("/w/patched.elf"));
		assertEquals("$elf = load \"/w/input.elf\"\n" +
			"$arr = dwarfscript compile \"/w/e.ds\"\n" +
			"replace section $elf \".eh_frame\" $arr[0]\n" +
			"replace section $elf \".eh_frame_hdr\" $arr[1]\n" +
			"replace section $elf \".gcc_except_table\" $arr[2]\n" +
			"save $elf \"/w/patched.elf\"\n", s);
	}

	@Test
	public void replaceScriptSkipsMissingSectionsAndKeepsIndexes() {
		String s = KatanaScripts.replaceScript(Path.of("/w/input.elf"), Path.of("/w/e.ds"),
			Set.of(".eh_frame", ".gcc_except_table"), Path.of("/w/patched.elf"));
		assertTrue(s.contains("replace section $elf \".eh_frame\" $arr[0]\n"));
		assertFalse(s.contains(".eh_frame_hdr"));
		assertTrue(s.contains("replace section $elf \".gcc_except_table\" $arr[2]\n"));
	}

	@Test(expected = IllegalArgumentException.class)
	public void replaceScriptNeedsOneSection() {
		KatanaScripts.replaceScript(Path.of("/w/input.elf"), Path.of("/w/e.ds"),
			Set.of(".text"), Path.of("/w/patched.elf"));
	}

	@Test
	public void importNameIsOneFileName() {
		assertEquals("cxxdemo-katana-20261220-015806",
			KatanaScripts.importName("cxxdemo", "20261220-015806"));
		assertEquals("a_b_c-katana-t", KatanaScripts.importName("a/b\\c", "t"));
	}

	@Test
	public void failureLinesFindsKatanaErrors() {
		String log = "Loaded ELF \"x\"\n" +
			"WARNING: Unable to execute command, error message is 'Cannot replace section'\n" +
			"Unable to parse file s.ds\n";
		assertEquals(2, KatanaScripts.failureLines(log).size());
		assertTrue(KatanaScripts.failureLines("Loaded ELF \"x\"\nSaved ELF object\n").isEmpty());
	}

	@Test
	public void readSectionNames64LittleEndian() throws IOException {
		Path f = writeElf(true, ByteOrder.LITTLE_ENDIAN);
		assertEquals(List.of(".eh_frame", ".gcc_except_table", ".shstrtab"),
			List.copyOf(KatanaScripts.readSectionNames(f)));
	}

	@Test
	public void readSectionNames32BigEndian() throws IOException {
		Path f = writeElf(false, ByteOrder.BIG_ENDIAN);
		assertEquals(List.of(".eh_frame", ".gcc_except_table", ".shstrtab"),
			List.copyOf(KatanaScripts.readSectionNames(f)));
	}

	@Test(expected = IOException.class)
	public void readSectionNamesRejectsNonElf() throws IOException {
		Path f = Files.createTempFile("notelf", ".bin");
		f.toFile().deleteOnExit();
		Files.write(f, new byte[64]);
		KatanaScripts.readSectionNames(f);
	}

	@Test(expected = IOException.class)
	public void readSectionNamesRejectsTruncatedFile() throws IOException {
		Path full = writeElf(true, ByteOrder.LITTLE_ENDIAN);
		byte[] b = Files.readAllBytes(full);
		Path f = Files.createTempFile("trunc", ".elf");
		f.toFile().deleteOnExit();
		Files.write(f, java.util.Arrays.copyOf(b, b.length - 8));
		KatanaScripts.readSectionNames(f);
	}

	/**
	 * Writes an ELF header, a section name table and four section headers
	 * (null, .eh_frame, .gcc_except_table, .shstrtab).
	 */
	static Path writeElf(boolean is64, ByteOrder order) throws IOException {
		byte[] strtab = "\0.eh_frame\0.gcc_except_table\0.shstrtab\0"
				.getBytes(StandardCharsets.US_ASCII);
		int[] nameOffsets = { 0, 1, 11, 29 };
		int ehSize = is64 ? 64 : 52;
		int shentsize = is64 ? 64 : 40;
		int strOff = ehSize;
		int shoff = (strOff + strtab.length + 7) & ~7;
		int shnum = 4;
		ByteBuffer b = ByteBuffer.allocate(shoff + shnum * shentsize).order(order);
		b.put(new byte[] { 0x7f, 'E', 'L', 'F', (byte) (is64 ? 2 : 1),
			(byte) (order == ByteOrder.LITTLE_ENDIAN ? 1 : 2), 1 });
		if (is64) {
			b.putLong(0x28, shoff);
			b.putShort(0x3a, (short) shentsize);
			b.putShort(0x3c, (short) shnum);
			b.putShort(0x3e, (short) 3);
		}
		else {
			b.putInt(0x20, shoff);
			b.putShort(0x2e, (short) shentsize);
			b.putShort(0x30, (short) shnum);
			b.putShort(0x32, (short) 3);
		}
		b.put(strOff, strtab);
		for (int i = 0; i < shnum; i++) {
			int base = shoff + i * shentsize;
			b.putInt(base, nameOffsets[i]);
			if (i == 3) {
				if (is64) {
					b.putLong(base + 0x18, strOff);
					b.putLong(base + 0x20, strtab.length);
				}
				else {
					b.putInt(base + 0x10, strOff);
					b.putInt(base + 0x14, strtab.length);
				}
			}
		}
		Path f = Files.createTempFile("katana-test", ".elf");
		f.toFile().deleteOnExit();
		Files.write(f, b.array());
		return f;
	}
}
