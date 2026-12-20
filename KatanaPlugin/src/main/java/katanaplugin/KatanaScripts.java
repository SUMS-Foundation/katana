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

import java.nio.file.Path;
import java.util.List;
import java.util.Set;

/**
 * Builds the Katana shell scripts that the plugin runs. This class has no Ghidra dependencies so that it can be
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
		return shellPreload(elf) +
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
		sb.append(shellPreload(elf));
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
		return log.lines().filter(l -> FAILURE_MARKERS.stream().anyMatch(l::contains)).toList();
	}
}
