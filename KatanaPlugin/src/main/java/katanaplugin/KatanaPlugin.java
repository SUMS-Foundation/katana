/*
 * Copyright 2025-2026 Rodrigo Branco (BSDaemon)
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

import java.awt.BorderLayout;
import java.awt.FlowLayout;
import java.awt.Font;
import java.io.BufferedWriter;
import java.io.File;
import java.io.IOException;
import java.io.OutputStream;
import java.io.OutputStreamWriter;
import java.nio.charset.StandardCharsets;
import java.nio.file.AccessMode;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.text.SimpleDateFormat;
import java.util.Comparator;
import java.util.Date;
import java.util.List;
import java.util.Set;
import java.util.concurrent.TimeUnit;
import java.util.stream.Collectors;
import java.util.stream.Stream;

import javax.swing.*;

import docking.ComponentProvider;
import docking.WindowPosition;
import docking.widgets.filechooser.GhidraFileChooser;
import ghidra.MiscellaneousPluginPackage;
import ghidra.app.plugin.PluginCategoryNames;
import ghidra.app.plugin.ProgramPlugin;
import ghidra.app.services.ProgramManager;
import ghidra.app.util.bin.ByteProvider;
import ghidra.app.util.bin.FileByteProvider;
import ghidra.app.util.bin.format.elf.ElfException;
import ghidra.app.util.bin.format.elf.ElfHeader;
import ghidra.app.util.bin.format.elf.ElfSectionHeader;
import ghidra.app.util.importer.MessageLog;
import ghidra.app.util.importer.ProgramLoader;
import ghidra.app.util.opinion.LoadResults;
import ghidra.framework.options.ToolOptions;
import ghidra.framework.plugintool.*;
import ghidra.framework.plugintool.util.PluginStatus;
import ghidra.program.database.mem.FileBytes;
import ghidra.program.model.listing.Program;
import ghidra.util.HelpLocation;
import ghidra.util.Msg;
import ghidra.util.Swing;
import ghidra.util.task.Task;
import ghidra.util.task.TaskMonitor;

/**
 * Runs Katana on the current program. Emit shows the program's .eh_frame
 * as Dwarfscript, Replace compiles the edited Dwarfscript back into a copy
 * of the ELF file, Import opens that copy, and Shell opens a Katana shell
 * with the program loaded.
 */
//@formatter:off
@PluginInfo(
	status = PluginStatus.STABLE,
	packageName = MiscellaneousPluginPackage.NAME,
	category = PluginCategoryNames.ANALYSIS,
	shortDescription = "Edit .eh_frame as Dwarfscript and patch ELF files with Katana.",
	description = "Katana Plugin: emit, edit and replace .eh_frame as Dwarfscript, " +
		"and open a Katana shell."
)
//@formatter:on
public class KatanaPlugin extends ProgramPlugin {

	static final String OPTIONS_CATEGORY = "Katana";
	static final String OPTION_KATANA_PATH = "Katana executable";
	static final String OPTION_TIMEOUT = "Katana timeout (seconds)";
	static final String PATCHED_FOLDER = "/katana-patched";
	static final int DEFAULT_TIMEOUT = 300;
	private static final Font MONO_FONT = new Font("Monospaced", Font.PLAIN, 12);

	private KatanaProvider provider;

	/**
	 * Plugin constructor.
	 *
	 * @param tool The plugin tool that this plugin is added to.
	 */
	public KatanaPlugin(PluginTool tool) {
		super(tool);
		provider = new KatanaProvider(this, getName());
		String topicName = this.getClass().getPackage().getName();
		provider.setHelpLocation(new HelpLocation(topicName, "Katana_Plugin"));
	}

	@Override
	public void init() {
		super.init();
		ToolOptions options = tool.getOptions(OPTIONS_CATEGORY);
		HelpLocation help = new HelpLocation(getClass().getPackage().getName(), "Options");
		options.registerOption(OPTION_KATANA_PATH, "", help,
			"Path to the katana executable. Leave empty to run katana from PATH.");
		options.registerOption(OPTION_TIMEOUT, DEFAULT_TIMEOUT, help,
			"Seconds to wait for an Emit or Replace run before stopping Katana.");
		provider.programActivated(getCurrentProgram());
	}

	@Override
	protected void programActivated(Program program) {
		provider.programActivated(program);
	}

	@Override
	protected void programClosed(Program program) {
		provider.programClosed(program);
	}

	@Override
	protected void dispose() {
		provider.dispose();
		super.dispose();
	}

	String getKatanaPathOption() {
		return tool.getOptions(OPTIONS_CATEGORY).getString(OPTION_KATANA_PATH, "");
	}

	int getTimeoutOption() {
		return tool.getOptions(OPTIONS_CATEGORY).getInt(OPTION_TIMEOUT, DEFAULT_TIMEOUT);
	}

	private static class KatanaProvider extends ComponentProvider {
		private final KatanaPlugin plugin;
		private final JPanel panel;
		private final JTextArea editor;
		private final JScrollPane editorScroll;
		private final JButton btnEmit;
		private final JButton btnReplace;
		private final JButton btnImport;
		private final JButton btnShell;
		private final JLabel status;
		private JPanel consolePanel;
		private JTextArea consoleOut;
		private JTextField consoleIn;

		private Path workDir;
		private Path srcElf;
		private Path dsFile;
		private Path dsEdit;
		private Path patchedElf;

		/** The active program. Read on the Swing thread and in tasks. */
		private volatile Program program;
		/** The program whose Dwarfscript is in the editor, or null. */
		private Program editorProgram;
		/** The program that patchedElf was built from, or null. */
		private Program patchedProgram;
		private boolean busy;

		/** The running Katana shell, or null when the shell is closed. */
		private Process shellProc;
		private BufferedWriter shellStdin;

		KatanaProvider(KatanaPlugin plugin, String owner) {
			super(plugin.getTool(), "Katana Plugin", owner);
			this.plugin = plugin;

			panel = new JPanel(new BorderLayout(8, 8));
			JPanel top = new JPanel(new FlowLayout(FlowLayout.LEFT, 8, 8));
			btnEmit = new JButton("Emit");
			btnReplace = new JButton("Replace");
			btnImport = new JButton("Import");
			btnShell = new JButton("Shell");
			top.add(btnEmit);
			top.add(btnReplace);
			top.add(btnImport);
			top.add(btnShell);

			editor = new JTextArea(18, 80);
			editor.setFont(MONO_FONT);
			editorScroll = new JScrollPane(editor, ScrollPaneConstants.VERTICAL_SCROLLBAR_AS_NEEDED,
				ScrollPaneConstants.HORIZONTAL_SCROLLBAR_AS_NEEDED);
			status = new JLabel("Ready.");

			panel.add(top, BorderLayout.NORTH);
			panel.add(editorScroll, BorderLayout.CENTER);
			panel.add(status, BorderLayout.SOUTH);
			buildConsolePanel();

			btnEmit.addActionListener(e -> startEmit());
			btnReplace.addActionListener(e -> startReplace());
			btnImport.addActionListener(e -> startImport());
			btnShell.addActionListener(e -> {
				if (shellProc != null) {
					closeShell();
				}
				else {
					openShell();
				}
			});
			setDefaultWindowPosition(WindowPosition.LEFT);
			setVisible(true);
		}

		@Override
		public JComponent getComponent() {
			return panel;
		}

		// ---- program state (Swing thread) ----

		void programActivated(Program p) {
			program = p;
			if (editorProgram != null && editorProgram != p) {
				editor.setText("");
				editorProgram = null;
				deleteQuietly(dsFile);
				deleteQuietly(dsEdit);
				setStatus(p == null ? "No active program."
						: "Active program changed. Run Emit for " + p.getName() + ".");
			}
		}

		void programClosed(Program p) {
			if (editorProgram == p) {
				editor.setText("");
				editorProgram = null;
			}
			if (patchedProgram == p) {
				patchedProgram = null;
				deleteQuietly(patchedElf);
			}
		}

		void dispose() {
			if (shellProc != null) {
				closeShell();
			}
			deleteWorkDir();
			removeFromTool();
		}

		private void setStatus(String text) {
			Swing.runIfSwingOrRunLater(() -> status.setText(text));
		}

		private void setBusy(boolean b) {
			Swing.runIfSwingOrRunLater(() -> {
				busy = b;
				setEditButtonsEnabled(!b);
				btnShell.setEnabled(!b);
			});
		}

		private void setEditButtonsEnabled(boolean enabled) {
			btnEmit.setEnabled(enabled);
			btnReplace.setEnabled(enabled);
			btnImport.setEnabled(enabled);
		}

		/** Shows c (the editor or the shell console) in the center of the panel. */
		private void showCenter(JComponent c) {
			panel.remove(c == editorScroll ? consolePanel : editorScroll);
			panel.add(c, BorderLayout.CENTER);
			panel.revalidate();
			panel.repaint();
		}

		// ---- work directory and input file ----

		private void ensureWorkDir() throws IOException {
			if (workDir != null && Files.isDirectory(workDir)) {
				return;
			}
			workDir = Files.createTempDirectory("katana_gh_");
			srcElf = workDir.resolve("input.elf");
			dsFile = workDir.resolve("eh_frame.ds");
			dsEdit = workDir.resolve("eh_frame_edit.ds");
			patchedElf = workDir.resolve("patched.elf");
			// Fail early if the temporary directory path cannot go into a script.
			KatanaScripts.quote(workDir);
		}

		private void deleteWorkDir() {
			if (workDir == null) {
				return;
			}
			try (Stream<Path> walk = Files.walk(workDir)) {
				walk.sorted(Comparator.reverseOrder()).forEach(KatanaProvider::deleteQuietly);
			}
			catch (IOException e) {
				Msg.warn(this, "Cannot delete " + workDir + ": " + e.getMessage());
			}
			workDir = null;
		}

		private static void deleteQuietly(Path p) {
			if (p == null) {
				return;
			}
			try {
				Files.deleteIfExists(p);
			}
			catch (IOException e) {
				Msg.warn(KatanaProvider.class, "Cannot delete " + p + ": " + e.getMessage());
			}
		}

		/**
		 * Copies the program's ELF file to input.elf in the work directory. Uses
		 * the file the program was imported from when it is still readable, then
		 * the original file bytes stored in the program, then a file the user picks.
		 */
		private void prepareSourceElf(Program p, TaskMonitor monitor) throws IOException {
			ensureWorkDir();
			Files.deleteIfExists(srcElf);
			String path = p.getExecutablePath();
			if (path != null && !path.isBlank()) {
				Path original = Path.of(path);
				if (Files.isRegularFile(original) && Files.isReadable(original)) {
					Files.copy(original, srcElf, StandardCopyOption.REPLACE_EXISTING);
					return;
				}
			}
			if (writeOriginalFileBytes(p, srcElf, monitor)) {
				return;
			}
			File chosen = Swing.runNow(() -> {
				GhidraFileChooser chooser = new GhidraFileChooser(panel);
				chooser.setTitle("Select the ELF file of " + p.getName());
				chooser.setApproveButtonText("Use this file");
				File f = chooser.getSelectedFile();
				chooser.dispose();
				return f;
			});
			if (chosen == null) {
				throw new IOException("The original file of " + p.getName() +
					" is not readable and no file was selected.");
			}
			Files.copy(chosen.toPath(), srcElf, StandardCopyOption.REPLACE_EXISTING);
		}

		/**
		 * Writes the file bytes Ghidra stored at import time, when the program has
		 * one FileBytes object that starts at file offset 0.
		 */
		private static boolean writeOriginalFileBytes(Program p, Path out, TaskMonitor monitor)
				throws IOException {
			List<FileBytes> all = p.getMemory().getAllFileBytes();
			if (all.size() != 1 || all.get(0).getFileOffset() != 0) {
				return false;
			}
			FileBytes fb = all.get(0);
			byte[] buf = new byte[0x10000];
			try (OutputStream os = Files.newOutputStream(out)) {
				for (long off = 0; off < fb.getSize();) {
					if (monitor.isCancelled()) {
						throw new IOException("Cancelled");
					}
					int len = (int) Math.min(buf.length, fb.getSize() - off);
					int n = fb.getOriginalBytes(off, buf, 0, len);
					if (n <= 0) {
						throw new IOException("Cannot read the stored file bytes at offset " + off);
					}
					os.write(buf, 0, n);
					off += n;
				}
			}
			return true;
		}

		/** Returns the section names of an ELF file, read with Ghidra's ELF parser. */
		private static Set<String> sectionNames(Path elf) throws IOException, ElfException {
			try (ByteProvider bytes = new FileByteProvider(elf.toFile(), null, AccessMode.READ)) {
				ElfHeader header = new ElfHeader(bytes, msg -> Msg.warn(KatanaProvider.class, msg));
				header.parse();
				return Stream.of(header.getSections())
						.map(ElfSectionHeader::getNameAsString)
						.collect(Collectors.toSet());
			}
		}

		/**
		 * Runs a script and returns its log. Throws if Katana fails, is cancelled,
		 * times out, or prints a failure line.
		 */
		private String runScript(String script, String tag, TaskMonitor monitor)
				throws IOException, InterruptedException {
			Path katana = KatanaRunner.findExecutable(plugin.getKatanaPathOption());
			Path scriptPath = workDir.resolve(tag + "_input.ds");
			Files.writeString(scriptPath, script, StandardCharsets.UTF_8);
			KatanaRunner.Result r = KatanaRunner.run(katana, workDir, scriptPath,
				plugin.getTimeoutOption(), monitor::isCancelled);
			Files.writeString(workDir.resolve("katana_" + tag + ".log"), r.log(),
				StandardCharsets.UTF_8);
			if (r.cancelled()) {
				throw new IOException("Cancelled");
			}
			if (r.timedOut()) {
				throw new IOException("Katana did not finish within " +
					plugin.getTimeoutOption() + " seconds");
			}
			List<String> failures = KatanaScripts.failureLines(r.log());
			if (r.exitCode() != 0 || !failures.isEmpty()) {
				String detail = failures.isEmpty() ? r.log().strip() : failures.get(0).strip();
				throw new IOException("Katana failed (exit " + r.exitCode() + "): " + detail);
			}
			return r.log();
		}

		/** Runs work as a background task with the buttons disabled. */
		private void launch(String title, Program p, Work work) {
			if (busy) {
				return;
			}
			if (p == null) {
				setStatus("No active program.");
				return;
			}
			setBusy(true);
			setStatus(title + "...");
			plugin.getTool().execute(new Task(title, true, false, false) {
				@Override
				public void run(TaskMonitor monitor) {
					try {
						work.run(monitor);
					}
					catch (Exception e) {
						setStatus(title + " failed: " + e.getMessage());
						Msg.error(KatanaProvider.this, title + " failed", e);
					}
					finally {
						setBusy(false);
					}
				}
			});
		}

		@FunctionalInterface
		private interface Work {
			void run(TaskMonitor monitor) throws Exception;
		}

		// ---- Emit ----

		private void startEmit() {
			Program p = program;
			launch("Emit", p, monitor -> {
				prepareSourceElf(p, monitor);
				Files.deleteIfExists(dsFile);
				runScript(KatanaScripts.emitScript(srcElf, dsFile), "emit", monitor);
				if (!Files.isRegularFile(dsFile)) {
					throw new IOException("Katana wrote no Dwarfscript");
				}
				String ds = Files.readString(dsFile, StandardCharsets.UTF_8);
				Files.copy(dsFile, dsEdit, StandardCopyOption.REPLACE_EXISTING);
				Swing.runNow(() -> {
					editor.setText(ds);
					editor.setCaretPosition(0);
					editorProgram = p;
				});
				setStatus("Emit OK: " + ds.length() + " characters of Dwarfscript for " +
					p.getName() + ".");
			});
		}

		// ---- Replace ----

		private void startReplace() {
			Program p = program;
			if (p != null && editorProgram != p) {
				setStatus("The editor does not hold Dwarfscript for " + p.getName() +
					". Run Emit first.");
				return;
			}
			String text = editor.getText();
			launch("Replace", p, monitor -> {
				prepareSourceElf(p, monitor);
				Files.writeString(dsEdit, text, StandardCharsets.UTF_8);
				Files.deleteIfExists(patchedElf);
				Swing.runNow(() -> patchedProgram = null);
				Set<String> sections = sectionNames(srcElf);
				runScript(KatanaScripts.replaceScript(srcElf, dsEdit, sections, patchedElf),
					"replace", monitor);
				if (!Files.isRegularFile(patchedElf)) {
					throw new IOException("Katana saved no patched file");
				}
				Swing.runNow(() -> patchedProgram = p);
				setStatus("Replace OK: patched.elf has " + Files.size(patchedElf) +
					" bytes. Click Import to open it.");
			});
		}

		// ---- Import ----

		private void startImport() {
			Program p = program;
			if (patchedProgram == null || patchedProgram != p || !Files.isRegularFile(patchedElf)) {
				setStatus("Nothing to import for this program. Run Replace first.");
				return;
			}
			String name = KatanaScripts.importName(p.getName(),
				new SimpleDateFormat("yyyyMMdd-HHmmss").format(new Date()));
			launch("Import", p, monitor -> {
				ProgramManager pm = plugin.getTool().getService(ProgramManager.class);
				if (pm == null) {
					throw new IOException("No program manager in this tool");
				}
				// Ghidra names the program after the file it loads, so load a
				// copy that carries the name of the project file.
				Path namedCopy = workDir.resolve(name).normalize();
				if (!workDir.equals(namedCopy.getParent())) {
					throw new IOException("Bad import name: " + name);
				}
				Files.copy(patchedElf, namedCopy, StandardCopyOption.REPLACE_EXISTING);
				MessageLog log = new MessageLog();
				try (LoadResults<Program> results = ProgramLoader.builder()
						.source(namedCopy.toFile())
						.project(plugin.getTool().getProject())
						.projectFolderPath(PATCHED_FOLDER)
						.name(name)
						.log(log)
						.monitor(monitor)
						.load()) {
					results.save(monitor);
					Program imported = results.getPrimaryDomainObject(this);
					try {
						Swing.runNow(() -> pm.openProgram(imported));
					}
					finally {
						imported.release(this);
					}
				}
				setStatus("Imported and opened " + PATCHED_FOLDER + "/" + name + ".");
			});
		}

		// ---- Shell ----

		private void buildConsolePanel() {
			consolePanel = new JPanel(new BorderLayout(4, 4));
			consoleOut = new JTextArea(18, 80);
			consoleOut.setEditable(false);
			consoleOut.setFont(MONO_FONT);
			consoleIn = new JTextField();
			consolePanel.add(new JScrollPane(consoleOut), BorderLayout.CENTER);
			consolePanel.add(consoleIn, BorderLayout.SOUTH);
			consoleIn.addActionListener(e -> {
				String line = consoleIn.getText();
				consoleIn.setText("");
				appendConsole("> " + line + "\n");
				writeToShell(line + "\n");
			});
		}

		private void appendConsole(String s) {
			Swing.runIfSwingOrRunLater(() -> {
				consoleOut.append(s);
				consoleOut.setCaretPosition(consoleOut.getDocument().getLength());
			});
		}

		private void writeToShell(String s) {
			try {
				if (shellStdin != null) {
					shellStdin.write(s);
					shellStdin.flush();
				}
			}
			catch (IOException e) {
				appendConsole("[write error] " + e.getMessage() + "\n");
			}
		}

		private void openShell() {
			Program p = program;
			if (p == null) {
				setStatus("No active program.");
				return;
			}
			try {
				Path katana = KatanaRunner.findExecutable(plugin.getKatanaPathOption());
				prepareSourceElf(p, TaskMonitor.DUMMY);
				String preload = KatanaScripts.shellPreload(srcElf);

				Process proc = KatanaRunner.start(katana, workDir);
				shellProc = proc;
				shellStdin = new BufferedWriter(
					new OutputStreamWriter(proc.getOutputStream(), StandardCharsets.UTF_8));
				KatanaRunner.pumpLines(proc.getInputStream(), line -> appendConsole(line + "\n"),
					() -> Swing.runLater(() -> {
						if (shellProc == proc) {
							status.setText("Shell exited.");
						}
					}), "katana-shell-output");

				showCenter(consolePanel);
				btnShell.setText("Close Shell");
				setEditButtonsEnabled(false);
				status.setText("Katana shell running. $elf holds " + p.getName() + ".");

				writeToShell(preload);
				appendConsole("> " + preload);
			}
			catch (Exception ex) {
				status.setText("Cannot open the shell: " + ex.getMessage());
				Msg.error(this, "Cannot open the Katana shell", ex);
				stopShellProcess();
			}
		}

		/** Closes stdin so that Katana exits, then kills it if it is still running. */
		private void stopShellProcess() {
			Process proc = shellProc;
			try {
				if (shellStdin != null) {
					shellStdin.close();
				}
			}
			catch (IOException ignored) {
				// Katana already exited.
			}
			if (proc != null) {
				try {
					if (!proc.waitFor(2, TimeUnit.SECONDS)) {
						proc.destroyForcibly();
					}
				}
				catch (InterruptedException e) {
					proc.destroyForcibly();
					Thread.currentThread().interrupt();
				}
			}
			shellProc = null;
			shellStdin = null;
		}

		private void closeShell() {
			stopShellProcess();
			showCenter(editorScroll);
			btnShell.setText("Shell");
			setEditButtonsEnabled(true);
			status.setText("Shell closed.");
		}
	}
}
