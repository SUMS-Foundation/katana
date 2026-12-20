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
import static org.junit.Assume.*;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Set;

import org.junit.Rule;
import org.junit.Test;
import org.junit.rules.TemporaryFolder;

/**
 * Runs the Emit and Replace scripts through Katana on a C and a C++ program,
 * then runs the patched programs. Skipped when katana (from PATH, or from the
 * KATANA environment variable), cc or c++ is missing.
 */
public class KatanaRoundTripTest {

	@Rule
	public TemporaryFolder tmp = new TemporaryFolder();

	@Test
	public void cProgramWithoutExceptionTable() throws Exception {
		roundTrip(TestPrograms.C, Set.of(".eh_frame", ".eh_frame_hdr"), "hi\n");
	}

	@Test
	public void cxxProgramWithExceptionTable() throws Exception {
		roundTrip(TestPrograms.CXX, Set.copyOf(KatanaScripts.COMPILED_SECTIONS), "e\nok\n");
	}

	private void roundTrip(String source, Set<String> sections, String expectedOutput)
			throws Exception {
		Path katana = katana();
		Path wd = tmp.newFolder().toPath();
		Path elf = TestPrograms.compile(wd, source, "input.elf");

		Path ds = wd.resolve("eh_frame.ds");
		runScript(katana, wd, "emit.ds", KatanaScripts.emitScript(elf, ds), ds);

		Path patched = wd.resolve("patched.elf");
		runScript(katana, wd, "replace.ds",
			KatanaScripts.replaceScript(elf, ds, sections, patched), patched);

		assertEquals(expectedOutput, TestPrograms.run(patched));
	}

	/** Runs a script and checks that it succeeded and wrote output. */
	private static void runScript(Path katana, Path wd, String name, String text, Path output)
			throws IOException, InterruptedException {
		Path script = wd.resolve(name);
		Files.writeString(script, text);
		KatanaRunner.Result r = KatanaRunner.run(katana, wd, script, 120, () -> false);
		assertEquals(r.log(), 0, r.exitCode());
		assertTrue(r.log(), KatanaScripts.failureLines(r.log()).isEmpty());
		assertTrue(Files.isRegularFile(output));
	}

	private static Path katana() {
		try {
			return KatanaRunner.findExecutable(System.getenv("KATANA"));
		}
		catch (IOException e) {
			assumeNoException("katana not available", e);
			return null;
		}
	}
}
