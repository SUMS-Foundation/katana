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
import java.util.concurrent.TimeUnit;

/** The C and C++ programs the tests patch, and how to build and run them. */
final class TestPrograms {

	static final String C = "#include <stdio.h>\nint main(void){puts(\"hi\");return 0;}\n";
	static final String CXX = "#include <cstdio>\n#include <stdexcept>\n" +
		"static int f(int x){if(x)throw std::runtime_error(\"e\");return 0;}\n" +
		"int main(int c,char**){try{f(c);}catch(std::exception&e){std::puts(e.what());}" +
		"std::puts(\"ok\");return 0;}\n";

	private TestPrograms() {
	}

	/** Compiles source (C or CXX) to dir/name. Skips the test without a compiler. */
	static Path compile(Path dir, String source, String name) throws Exception {
		String compiler = source.equals(CXX) ? "c++" : "cc";
		Path src = dir.resolve(source.equals(CXX) ? "t.cpp" : "t.c");
		Files.writeString(src, source);
		Path out = dir.resolve(name);
		int exit = -1;
		try {
			Process p = new ProcessBuilder(compiler, "-O0", "-o", out.toString(), src.toString())
					.inheritIO().start();
			exit = p.waitFor(120, TimeUnit.SECONDS) ? p.exitValue() : -1;
		}
		catch (IOException e) {
			// no compiler
		}
		assumeTrue(compiler + " not available", exit == 0);
		return out;
	}

	/** Runs exe, checks that it exits with 0 and returns what it printed. */
	static String run(Path exe) throws Exception {
		assertTrue(exe.toFile().setExecutable(true));
		Path out = exe.resolveSibling("run.out");
		Process p = new ProcessBuilder(exe.toString()).redirectErrorStream(true)
				.redirectOutput(out.toFile()).start();
		assertTrue(p.waitFor(30, TimeUnit.SECONDS));
		assertEquals(0, p.exitValue());
		return Files.readString(out);
	}
}
