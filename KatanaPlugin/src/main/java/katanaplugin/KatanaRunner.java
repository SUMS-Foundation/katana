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

import java.io.BufferedReader;
import java.io.File;
import java.io.IOException;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.concurrent.TimeUnit;
import java.util.function.BooleanSupplier;

/**
 * Finds the Katana executable and runs Katana scripts. This class has no Ghidra
 * dependencies so that it can be tested on its own.
 */
public final class KatanaRunner {

	/** Exit code, log and how the run ended. */
	public record Result(int exitCode, String log, boolean cancelled, boolean timedOut) {
	}

	private KatanaRunner() {
	}

	/**
	 * Returns the Katana executable to run.
	 *
	 * @param configured the path set in the tool options; blank means search PATH
	 * @return the executable
	 * @throws IOException if no executable file is found
	 */
	public static Path findExecutable(String configured) throws IOException {
		if (configured != null && !configured.isBlank()) {
			Path p = Path.of(configured.trim());
			if (Files.isRegularFile(p) && Files.isExecutable(p)) {
				return p;
			}
			throw new IOException("Katana executable not found or not executable: " + p);
		}
		String pathVar = System.getenv("PATH");
		if (pathVar != null) {
			for (String dir : pathVar.split(File.pathSeparator)) {
				if (dir.isEmpty()) {
					continue;
				}
				Path p = Path.of(dir, "katana");
				if (Files.isRegularFile(p) && Files.isExecutable(p)) {
					return p;
				}
			}
		}
		throw new IOException("katana is not on PATH. Set its path in the tool options " +
			"(Edit > Tool Options > Katana).");
	}

	/**
	 * Runs "katana script" in workDir and waits for it to end.
	 *
	 * @param katana the Katana executable
	 * @param workDir the working directory
	 * @param script the script file
	 * @param timeoutSeconds how long to wait before killing Katana
	 * @param cancelled polled while waiting; Katana is killed when it returns true
	 * @return the result
	 * @throws IOException if Katana cannot be started
	 * @throws InterruptedException if the calling thread is interrupted
	 */
	public static Result run(Path katana, Path workDir, Path script, long timeoutSeconds,
			BooleanSupplier cancelled) throws IOException, InterruptedException {
		ProcessBuilder pb = new ProcessBuilder(katana.toString(), script.toString());
		pb.directory(workDir.toFile());
		pb.redirectErrorStream(true);
		Process p = pb.start();
		p.getOutputStream().close();

		StringBuilder log = new StringBuilder();
		Thread pump = new Thread(() -> {
			try (BufferedReader r = new BufferedReader(
				new InputStreamReader(p.getInputStream(), StandardCharsets.UTF_8))) {
				String line;
				while ((line = r.readLine()) != null) {
					synchronized (log) {
						log.append(line).append('\n');
					}
				}
			}
			catch (IOException e) {
				// The process was killed; the log so far is kept.
			}
		}, "katana-output");
		pump.setDaemon(true);
		pump.start();

		long deadline = System.nanoTime() + TimeUnit.SECONDS.toNanos(timeoutSeconds);
		boolean wasCancelled = false;
		boolean timedOut = false;
		while (!p.waitFor(200, TimeUnit.MILLISECONDS)) {
			if (cancelled.getAsBoolean()) {
				wasCancelled = true;
			}
			else if (System.nanoTime() - deadline > 0) {
				timedOut = true;
			}
			if (wasCancelled || timedOut) {
				p.destroyForcibly();
				p.waitFor(5, TimeUnit.SECONDS);
				break;
			}
		}
		pump.join(2000);
		int exit = p.isAlive() ? -1 : p.exitValue();
		String text;
		synchronized (log) {
			text = log.toString();
		}
		return new Result(exit, text, wasCancelled, timedOut);
	}
}
