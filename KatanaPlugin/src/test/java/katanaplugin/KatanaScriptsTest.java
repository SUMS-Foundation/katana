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
}
