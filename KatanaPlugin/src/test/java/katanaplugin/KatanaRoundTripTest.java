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
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Set;
import java.util.concurrent.TimeUnit;

import org.junit.Test;

/**
 * Runs the Emit and Replace scripts through Katana on a C and a C++ program,
 * then runs the patched programs. Skipped when katana (from PATH, or from the
 * KATANA environment variable), cc or c++ is missing.
 */
public class KatanaRoundTripTest {

	private static final String C_SOURCE =
		"#include <stdio.h>\nint main(void){puts(\"hi\");return 0;}\n";

	private static final String CXX_SOURCE = "#include <cstdio>\n#include <stdexcept>\n" +
		"static int f(int x){if(x)throw std::runtime_error(\"e\");return 0;}\n" +
		"int main(int c,char**){try{f(c);}catch(std::exception&e){std::puts(e.what());}" +
		"std::puts(\"ok\");return 0;}\n";

	@Test
	public void cProgramWithoutExceptionTable() throws Exception {
		roundTrip("cc", "test.c", C_SOURCE, Set.of(".eh_frame", ".eh_frame_hdr"), "hi\n");
	}

	@Test
	public void cxxProgramWithExceptionTable() throws Exception {
		roundTrip("c++", "test.cpp", CXX_SOURCE, Set.copyOf(KatanaScripts.COMPILED_SECTIONS),
			"e\nok\n");
	}

	private static void roundTrip(String compiler, String srcName, String source,
			Set<String> sections, String expectedOutput) throws Exception {
		Path katana = katana();
		Path wd = Files.createTempDirectory("katana-roundtrip");
		Path src = wd.resolve(srcName);
		Files.writeString(src, source);
		Path elf = wd.resolve("input.elf");
		assumeTrue(compiler + " not available",
			exec(wd, compiler, "-O0", "-o", elf.toString(), src.toString()) == 0);

		Path ds = wd.resolve("eh_frame.ds");
		runScript(katana, wd, "emit.ds", KatanaScripts.emitScript(elf, ds), ds);

		Path patched = wd.resolve("patched.elf");
		runScript(katana, wd, "replace.ds",
			KatanaScripts.replaceScript(elf, ds, sections, patched), patched);

		assertTrue(patched.toFile().setExecutable(true));
		Path out = wd.resolve("run.out");
		ProcessBuilder pb = new ProcessBuilder(patched.toString()).directory(wd.toFile())
				.redirectErrorStream(true).redirectOutput(out.toFile());
		Process p = pb.start();
		assertTrue(p.waitFor(30, TimeUnit.SECONDS));
		assertEquals(0, p.exitValue());
		assertEquals(expectedOutput, Files.readString(out, StandardCharsets.UTF_8));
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

	private static int exec(Path wd, String... cmd) {
		try {
			Process p = new ProcessBuilder(cmd).directory(wd.toFile()).inheritIO().start();
			return p.waitFor(120, TimeUnit.SECONDS) ? p.exitValue() : -1;
		}
		catch (IOException | InterruptedException e) {
			return -1;
		}
	}
}
