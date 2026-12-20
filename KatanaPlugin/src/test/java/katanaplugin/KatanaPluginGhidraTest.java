package katanaplugin;

import static org.junit.Assert.*;
import static org.junit.Assume.*;

import java.awt.Container;
import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.concurrent.TimeUnit;

import javax.swing.*;

import org.junit.*;

import docking.ComponentProvider;
import ghidra.app.services.ProgramManager;
import ghidra.framework.model.DomainFolder;
import ghidra.framework.plugintool.PluginTool;
import ghidra.program.model.listing.Program;
import ghidra.test.AbstractGhidraHeadedIntegrationTest;
import ghidra.test.TestEnv;

/**
 * Loads KatanaPlugin into a Ghidra tool and drives its buttons. Needs cc, c++
 * and a display (Xvfb works). Skipped without katana on PATH.
 */
public class KatanaPluginGhidraTest extends AbstractGhidraHeadedIntegrationTest {

	private static final String CXX = "#include <cstdio>\n#include <stdexcept>\n" +
		"static int f(int x){if(x)throw std::runtime_error(\"e\");return 0;}\n" +
		"int main(int c,char**){try{f(c);}catch(std::exception&e){std::puts(e.what());}" +
		"std::puts(\"ok\");return 0;}\n";
	private static final String C = "#include <stdio.h>\nint main(void){puts(\"hi\");return 0;}\n";

	private TestEnv env;
	private PluginTool tool;
	private ComponentProvider provider;
	private Path work;

	@Before
	public void setUp() throws Exception {
		try {
			KatanaRunner.findExecutable("");
		}
		catch (IOException e) {
			assumeNoException("katana not on PATH", e);
		}
		env = new TestEnv();
		work = Files.createTempDirectory("katana-ghidra-test");
		tool = env.showTool();
		tool.addPlugin(KatanaPlugin.class.getName());
		provider = tool.getComponentProvider("Katana Plugin");
		assertNotNull("provider not registered", provider);
	}

	@After
	public void tearDown() {
		if (env != null) {
			env.dispose();
		}
	}

	@Test
	public void emitReplaceImportOnCxxProgram() throws Exception {
		importAndOpen(compile("c++", "t.cpp", CXX, "cxxprog"));
		click("Emit");
		waitForStatus("Emit OK");
		assertTrue(editorText().length() > 100);

		click("Replace");
		waitForStatus("Replace OK");

		click("Import");
		waitForStatus("Imported and opened");
		DomainFolder folder = env.getProject().getProjectData().getFolder("/katana-patched");
		assertNotNull(folder);
		assertEquals(1, folder.getFiles().length);
		ProgramManager pm = tool.getService(ProgramManager.class);
		assertEquals(2, runSwing(() -> pm.getAllOpenPrograms().length).intValue());

		// The imported program is named like its project file, not "patched.elf".
		String fileName = folder.getFiles()[0].getName();
		assertTrue(fileName.startsWith("cxxprog-katana-"));
		Program imported = runSwing(() -> pm.getCurrentProgram());
		assertEquals(fileName, imported.getName());

		// The imported program is a real, runnable patched ELF.
		Path patched = work.resolve("patched-copy");
		Files.copy(findPatched(), patched);
		assertEquals("e\nok\n", run(patched));
	}

	@Test
	public void replaceWorksOnCProgramWithoutExceptionTable() throws Exception {
		importAndOpen(compile("cc", "t.c", C, "cprog"));
		click("Emit");
		waitForStatus("Emit OK");
		click("Replace");
		waitForStatus("Replace OK");
		Path patched = work.resolve("patched-copy");
		Files.copy(findPatched(), patched);
		assertEquals("hi\n", run(patched));
	}

	@Test
	public void craftedFileNameDoesNotRunCommands() throws Exception {
		Path elf = compile("cc", "t.c", C, "foo");
		Path crafted = work.resolve("foo\"; ! touch pwned #");
		Files.copy(elf, crafted);
		importAndOpen(crafted);
		click("Emit");
		waitForStatus("Emit OK");
		click("Replace");
		waitForStatus("Replace OK");
		assertFalse(Files.exists(work.resolve("pwned")));
		assertFalse(Files.exists(Path.of(System.getProperty("java.io.tmpdir"), "pwned")));
	}

	@Test
	public void emitUsesStoredBytesWhenOriginalFileIsGone() throws Exception {
		Path elf = compile("c++", "t.cpp", CXX, "gone");
		importAndOpen(elf);
		Files.delete(elf);
		click("Emit");
		waitForStatus("Emit OK");
		click("Replace");
		waitForStatus("Replace OK");
	}

	@Test
	public void replaceRefusesDwarfscriptFromAnotherProgram() throws Exception {
		Program a = importAndOpen(compile("c++", "t.cpp", CXX, "progA"));
		click("Emit");
		waitForStatus("Emit OK");
		Program b = importAndOpen(compile("cc", "t.c", C, "progB"));
		waitForCondition(() -> editorText().isEmpty(), "editor not cleared on program switch");
		click("Replace");
		waitForStatus("does not hold Dwarfscript");
		assertNotNull(a);
		assertNotNull(b);
	}

	@Test
	public void shellShowsOutputWhileOpenAndCloses() throws Exception {
		importAndOpen(compile("cc", "t.c", C, "shellprog"));
		click("Shell");
		waitForStatus("Katana shell running");
		JTextArea console = consoleArea();
		waitForCondition(() -> runSwing(() -> console.getText()).contains("Loaded ELF"),
			"no Katana output while the shell is open");
		click("Close Shell");
		waitForStatus("Shell closed.");
	}

	@Test
	public void missingKatanaReportsError() throws Exception {
		importAndOpen(compile("cc", "t.c", C, "nokatana"));
		tool.getOptions("Katana").setString("Katana executable", "/nonexistent/katana");
		click("Emit");
		waitForStatus("Emit failed");
		assertTrue(status().contains("not found"));
	}

	@Test
	public void replaceUsesSectionsOfTheFileNotBlockNames() throws Exception {
		Program p = importAndOpen(compile("c++", "t.cpp", CXX, "renamed"));
		int tx = p.startTransaction("rename");
		p.getMemory().getBlock(".eh_frame").setName("my_frames");
		p.endTransaction(tx, true);
		click("Emit");
		waitForStatus("Emit OK");
		click("Replace");
		waitForStatus("Replace OK");
		assertTrue(Files.readString(findPatched().resolveSibling("replace_input.ds"))
				.contains("replace section $elf \".eh_frame\""));
	}

	// ---- helpers ----

	private Path compile(String compiler, String srcName, String source, String outName)
			throws Exception {
		Path src = work.resolve(srcName);
		Files.writeString(src, source);
		Path out = work.resolve(outName);
		Process p = new ProcessBuilder(compiler, "-O0", "-o", out.toString(), src.toString())
				.inheritIO().start();
		assertTrue(p.waitFor(120, TimeUnit.SECONDS));
		assertEquals(0, p.exitValue());
		return out;
	}

	private Program importAndOpen(Path elf) throws Exception {
		Program p = env.getGhidraProject().importProgram(elf.toFile());
		env.open(p);
		waitForSwing();
		ProgramManager pm = tool.getService(ProgramManager.class);
		runSwing(() -> pm.openProgram(p));
		waitForSwing();
		return p;
	}

	private void click(String text) {
		AbstractButton b = findAbstractButtonByText((Container) provider.getComponent(), text);
		assertNotNull("button " + text, b);
		waitForCondition(() -> runSwing(() -> b.isEnabled()), "button disabled: " + text);
		pressButton(b, false);
		waitForSwing();
	}

	private String status() {
		return runSwing(() -> {
			JLabel l = findComponent((Container) provider.getComponent(), JLabel.class);
			return l.getText();
		});
	}

	private void waitForStatus(String part) {
		waitForCondition(() -> status().contains(part), () -> "status was: " + status());
	}

	private String editorText() {
		return runSwing(() -> {
			JScrollPane sp = findComponent((Container) provider.getComponent(), JScrollPane.class);
			return ((JTextArea) sp.getViewport().getView()).getText();
		});
	}

	private JTextArea consoleArea() {
		return runSwing(() -> {
			JScrollPane sp = findComponent((Container) provider.getComponent(), JScrollPane.class);
			return (JTextArea) sp.getViewport().getView();
		});
	}

	private Path findPatched() throws Exception {
		try (var s = Files.walk(Path.of(System.getProperty("java.io.tmpdir")), 2)) {
			return s.filter(f -> f.getFileName().toString().equals("patched.elf") &&
				f.getParent().getFileName().toString().startsWith("katana_gh_"))
					.max((x, y) -> Long.compare(x.toFile().lastModified(), y.toFile().lastModified()))
					.orElseThrow();
		}
	}

	private String run(Path exe) throws Exception {
		assertTrue(exe.toFile().setExecutable(true));
		File out = work.resolve("run.out").toFile();
		Process p = new ProcessBuilder(exe.toString()).redirectErrorStream(true)
				.redirectOutput(out).start();
		assertTrue(p.waitFor(30, TimeUnit.SECONDS));
		assertEquals(0, p.exitValue());
		return Files.readString(out.toPath());
	}
}
