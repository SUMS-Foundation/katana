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
import java.io.InputStream;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.TimeUnit;
import java.util.function.BooleanSupplier;
import java.util.function.Consumer;

/**
 * Finds the Katana executable and runs Katana scripts. This class has no Ghidra
 * dependencies so that it can be tested on its own.
 */
public final class KatanaRunner {

	/** How a run ended. */
	public enum Outcome {
		/** Katana exited by itself. */
		EXITED,
		/** Katana was killed because the run was cancelled. */
		CANCELLED,
		/** Katana was killed because it ran past the timeout. */
		TIMED_OUT
	}

	/** Exit code (-1 if Katana did not exit), log and how the run ended. */
	public record Result(int exitCode, String log, Outcome outcome) {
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
			if (isExecutableFile(p)) {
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
				if (isExecutableFile(p)) {
					return p;
				}
			}
		}
		throw new IOException("katana is not on PATH. Set its path in the tool options " +
			"(Edit > Tool Options > Katana).");
	}

	private static boolean isExecutableFile(Path p) {
		return Files.isRegularFile(p) && Files.isExecutable(p);
	}

	/** Starts Katana with args in workDir, with stderr merged into stdout. */
	public static Process start(Path katana, Path workDir, String... args) throws IOException {
		List<String> cmd = new ArrayList<>();
		cmd.add(katana.toString());
		cmd.addAll(List.of(args));
		return new ProcessBuilder(cmd).directory(workDir.toFile()).redirectErrorStream(true)
				.start();
	}

	/**
	 * Starts a daemon thread that passes each line of in to sink, then runs
	 * onEnd when in ends or fails (e.g. because the process was killed).
	 */
	public static Thread pumpLines(InputStream in, Consumer<String> sink, Runnable onEnd,
			String name) {
		Thread t = new Thread(() -> {
			try (BufferedReader r =
				new BufferedReader(new InputStreamReader(in, StandardCharsets.UTF_8))) {
				String line;
				while ((line = r.readLine()) != null) {
					sink.accept(line);
				}
			}
			catch (IOException e) {
				// The process ended or was killed; the lines so far were passed on.
			}
			finally {
				onEnd.run();
			}
		}, name);
		t.setDaemon(true);
		t.start();
		return t;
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
		Process p = start(katana, workDir, script.toString());
		try {
			p.getOutputStream().close();

			StringBuffer log = new StringBuffer();
			Thread pump = pumpLines(p.getInputStream(), line -> log.append(line).append('\n'),
				() -> {}, "katana-output");

			long deadline = System.nanoTime() + TimeUnit.SECONDS.toNanos(timeoutSeconds);
			Outcome outcome = Outcome.EXITED;
			while (outcome == Outcome.EXITED && !p.waitFor(200, TimeUnit.MILLISECONDS)) {
				if (cancelled.getAsBoolean()) {
					outcome = Outcome.CANCELLED;
				}
				else if (System.nanoTime() - deadline > 0) {
					outcome = Outcome.TIMED_OUT;
				}
			}
			if (outcome != Outcome.EXITED) {
				p.destroyForcibly();
				p.waitFor(5, TimeUnit.SECONDS);
			}
			pump.join(2000);
			int exit = p.isAlive() ? -1 : p.exitValue();
			return new Result(exit, log.toString(), outcome);
		}
		finally {
			// Do not leave Katana running if this thread was interrupted.
			p.destroyForcibly();
		}
	}
}
