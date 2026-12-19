/* ###
 * IP: GHIDRA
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
import java.io.BufferedReader;
import java.io.BufferedWriter;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.OutputStreamWriter;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;

import javax.swing.*;

import docking.ComponentProvider;
import docking.WindowPosition;
import ghidra.MiscellaneousPluginPackage;
import ghidra.app.plugin.PluginCategoryNames;
import ghidra.app.plugin.ProgramPlugin;
import ghidra.app.util.importer.MessageLog;
import ghidra.framework.plugintool.*;
import ghidra.framework.plugintool.util.PluginStatus;
import ghidra.program.model.listing.Program;
import ghidra.util.HelpLocation;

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
	shortDescription = "Katana Plugin.",
	description = "Katana Plugin: emit, edit and replace .eh_frame as Dwarfscript, and open a Katana shell."
)
//@formatter:on
public class KatanaPlugin extends ProgramPlugin {

	KatanaProvider provider;

	/**
	 * Plugin constructor.
	 * 
	 * @param tool The plugin tool that this plugin is added to.
	 */
	public KatanaPlugin(PluginTool tool) {
		super(tool);

		String pluginName = getName();
		provider = new KatanaProvider(this, pluginName);

		String topicName = this.getClass().getPackage().getName();
		String anchorName = "HelpAnchor";
		provider.setHelpLocation(new HelpLocation(topicName, anchorName));
	}

	@Override
	public void init() {
		super.init();
		provider.setProgram(getCurrentProgram());
	}
    
	@Override
    protected void programActivated(Program program) {
        provider.setProgram(program); 
    }
	
	
	private static class KatanaProvider extends ComponentProvider {
	    private final JPanel panel;
	    private final JTextArea editor;
	    private final JButton btnEmit;
	    private final JButton btnReplace;
	    private final JButton btnImport;
	    private final JButton btnShell;
	    private final JLabel status;
	    private static final String KATANA_BIN = "/home/user/project/katana_fix/katana_0/src/katana";
	    private Path workDir;
	    private Path srcElf, dsFile, dsEdit, patchedElf;
	    private Program program;
	    private JScrollPane editorScroll;
	    private JPanel consolePanel;
	    private JTextArea consoleOut;
	    private JTextField consoleIn;
	    //shell
	    private boolean shellOpen = false;
	    private Process shellProc = null;
	    private BufferedWriter shellStdin = null;
	    private Thread shellPump = null;
	    
	    void setProgram(ghidra.program.model.listing.Program p) {
	        this.program = p;
	    }
	    private void initWorkdir() {
	        try	 {
	            workDir = Files.createTempDirectory("katana_gh_");
	            dsFile = workDir.resolve("eh_frame.ds");
	            dsEdit = workDir.resolve("eh_frame_edit.ds");
	            patchedElf = workDir.resolve("patched.elf");	        
	        } catch (IOException e) {
	            System.err.println("[initWorkdir] failed");
	        }
	    }
	    
	    private boolean prepareSourceElf() {
	        if (program == null) {
	            status.setText("No active program.");
	            return false;
	        }
	        try {
	            String path = program.getExecutablePath();
	            if (path != null && !path.isBlank() && java.nio.file.Files.isReadable(java.nio.file.Paths.get(path))) {
	                srcElf = java.nio.file.Paths.get(path);
	                return true;
	            }
	            //fallback
	            srcElf = workDir.resolve("input.bin");
	            dumpProgramBytes(program, srcElf);
	            return true;
	        } catch (Exception ex) {
	            status.setText("Cannot prepare the ELF file: " + ex.getMessage());
	            ex.printStackTrace();
	            return false;
	        }
	    }
	    
	    private static void dumpProgramBytes(ghidra.program.model.listing.Program prog, Path out) throws IOException {
	        try (java.io.OutputStream os = java.nio.file.Files.newOutputStream(out)) {
	            var mem = prog.getMemory();
	            var af = prog.getAddressFactory();
	            var sp = af.getDefaultAddressSpace();
	            long min = prog.getMinAddress().getOffset();
	            long max = prog.getMaxAddress().getOffset();
	            byte[] buf = new byte[0x10000];
	            for (long off = min; off < max; ) {
	                int n = (int)Math.min(buf.length, (max - off));
	                mem.getBytes(sp.getAddress(off), buf);
	                os.write(buf, 0, n);
	                off += n;
	            }
	        } catch (Exception e) {
	        	System.out.println("[katana plugin] error dumping program to disk");
	        }
	    }
	    private String runKatana(String scriptBody, String tag) throws IOException, InterruptedException {
	        if (workDir == null) throw new IOException("Work directory not initialized");

	        Path scriptPath = workDir.resolve(tag + "_input.ds");
	        Files.writeString(scriptPath, scriptBody);

	        ProcessBuilder pb = new ProcessBuilder(KATANA_BIN, scriptPath.toString());
	        pb.directory(workDir.toFile());
	        pb.redirectErrorStream(true);
	        Process p = pb.start();

	        StringBuilder log = new StringBuilder();
	        try (BufferedReader r = new BufferedReader(new InputStreamReader(p.getInputStream()))) {
	            String line;
	            while ((line = r.readLine()) != null) log.append(line).append('\n');
	        }
	        int rc = p.waitFor();

	        Path logFile = workDir.resolve("katana_" + tag + ".log");
	        Files.writeString(logFile, log.toString());

	        if (rc != 0) throw new IOException("Katana rc=" + rc + "\n" + log);
	        return log.toString();
	    }
	    private void emitHandler() {
	    	status.setText("Emit clicked");
	    	String output;
	    	try {
	    		prepareSourceElf();
	    		output = runKatana("$elf = load \""+srcElf+"\"\n"
	    				+ "dwarfscript emit \".eh_frame\" $elf \""+dsFile+"\"\n",
	    				"_rnd_");
	    		System.out.println(output);
	    		Files.copy(dsFile, dsEdit, StandardCopyOption.REPLACE_EXISTING);

                String ds = Files.readString(dsEdit, StandardCharsets.UTF_8);

                SwingUtilities.invokeLater(() -> {
                    editor.setText(ds);
                    editor.setCaretPosition(0);
                    status.setText("Emit OK → " + dsFile.getFileName() + " (" + ds.length() + " chars)");
                });
	    		
	    	} catch (Exception e) {
				// TODO: handle exception
			}
	    	
	    }
	    private void replaceHandler() {
	        status.setText("Replace clicked");
	        try {
	            if (!prepareSourceElf()) {
	                status.setText("No active ELF to replace sections in.");
	                return;
	            }

	            Files.writeString(dsEdit, editor.getText(), StandardCharsets.UTF_8);

	            String script =
	                "$elf = load \"" + srcElf.toString() + "\"\n" +
	                "$arr = dwarfscript compile \"" + dsEdit.toString() + "\"\n" +
	                "replace section $elf \".eh_frame\" $arr[0]\n" +
	                "replace section $elf \".eh_frame_hdr\" $arr[1]\n" +
	                "replace section $elf \".gcc_except_table\" $arr[2]\n" +
	                "save $elf \"" + patchedElf.toString() + "\"\n";

	            String out = runKatana(script, "replace");
	            System.out.println(out);

	            long sz = Files.size(patchedElf);
	            status.setText("Replace+Save OK → " + patchedElf.getFileName() + " (" + sz + " bytes)");
	        } catch (Exception e) {
	            status.setText("Replace failed: " + e.getMessage());
	            e.printStackTrace();
	        }
	    }
	    
	    private void importHandler() {
	        status.setText("Import clicked");
	        try {
	            if (patchedElf == null || !Files.isRegularFile(patchedElf)) {
	                status.setText("Nothing to import. Run Replace first.");
	                return;
	            }
	            ghidra.program.model.listing.Program prog =
	                //ghidra.app.util.importer.AutoImporter.importByUsingBestGuess(
	                //    patchedElf.toFile(), getTool().getProject(), this, ghidra.util.task.TaskMonitor.DUMMY);
	            ghidra.app.util.importer.AutoImporter.importByUsingBestGuess(
	            		patchedElf.toFile(), 
	            		null, 
	            		"/", 
	            		this,
	            		new MessageLog(),
	        			ghidra.util.task.TaskMonitor.DUMMY).getPrimaryDomainObject();
	            if (prog == null) {
	                status.setText("Import failed (null).");
	                return;
	            }
	            ghidra.app.services.ProgramManager pm = getTool().getService(ghidra.app.services.ProgramManager.class);
	            if (pm != null) {
	                pm.openProgram(prog.getDomainFile());
	                status.setText("Imported and opened: " + patchedElf.getFileName());
	            } else {
	                status.setText("Imported (no ProgramManager to open).");
	            }
	        } catch (Exception e) {
	            status.setText("Import failed: " + e.getMessage());
	            e.printStackTrace();
	        }
	    }
	    
	    private void appendConsole(String s) {
	        SwingUtilities.invokeLater(() -> {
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
	        } catch (IOException e) {
	            appendConsole("[write error] " + e.getMessage() + "\n");
	        }
	    }

	    
	    private void closeShell() {
	        try {
	            writeToShell("quit\n");
	        } catch (Exception ignored) {}

	        try { if (shellStdin != null) shellStdin.close(); } catch (Exception ignored) {}
	        try { if (shellProc != null) shellProc.destroy(); } catch (Exception ignored) {}
	        try { if (shellPump != null) shellPump.interrupt(); } catch (Exception ignored) {}

	        shellProc = null;
	        shellStdin = null;
	        shellPump = null;
	        shellOpen = false;

	        panel.remove(consolePanel);
	        panel.add(editorScroll, BorderLayout.CENTER);
	        panel.revalidate(); panel.repaint();
	        btnShell.setText("Shell");
	        status.setText("Shell closed.");
	    }

	    
	    private void openShell() {
	        try {
	            if (!prepareSourceElf()) {
	                status.setText("No active ELF for the shell.");
	                return;
	            }
	            panel.remove(editorScroll);
	            panel.add(consolePanel, BorderLayout.CENTER);
	            panel.revalidate(); panel.repaint();
	            btnShell.setText("Close Shell");
	            shellOpen = true;
	            status.setText("Running katana shell");

	            ProcessBuilder pb = new ProcessBuilder(KATANA_BIN);
	            pb.directory(workDir.toFile());
	            pb.redirectErrorStream(true);
	            shellProc = pb.start();
	            shellStdin = new BufferedWriter(new OutputStreamWriter(shellProc.getOutputStream()));

	            shellPump = new Thread(() -> {
	                try (BufferedReader r = new BufferedReader(new InputStreamReader(shellProc.getInputStream()))) {
	                    String line;
	                    while ((line = r.readLine()) != null) {
	                        appendConsole(line + "\n");
	                    }
	                } catch (IOException ignored) {
	                } finally {
	                    SwingUtilities.invokeLater(() -> {
	                        if (shellOpen) status.setText("Shell exited.");
	                    });
	                }
	            }, "katana-shell-pump");
	            shellPump.setDaemon(true);
	            shellPump.start();

	            writeToShell("$elf = load \"" + srcElf.toString() + "\"\n");
	            appendConsole("[loaded ELF] " + srcElf + "\n");

	        } catch (Exception ex) {
	            status.setText("Cannot open the shell: " + ex.getMessage());
	            ex.printStackTrace();
	            try { closeShell(); } catch (Exception ignore) {}
	        }
	    }

	    
	    private void buildConsolePanel() {
	        consolePanel = new JPanel(new BorderLayout(4,4));
	        consoleOut = new JTextArea(18, 80);
	        consoleOut.setEditable(false);
	        consoleOut.setFont(new java.awt.Font("Monospaced", java.awt.Font.PLAIN, 12));
	        consoleIn = new JTextField();
	        consolePanel.add(new JScrollPane(consoleOut), BorderLayout.CENTER);
	        consolePanel.add(consoleIn, BorderLayout.SOUTH);

	        consoleIn.addActionListener(e -> {
	            String line = consoleIn.getText();
	            consoleIn.setText("");
	            writeToShell(line + "\n");
	            appendConsole("> " + line + "\n");
	        });
	    }
	    
	    public KatanaProvider(Plugin plugin, String owner) {
	        super(plugin.getTool(), "Katana Plugin", owner);
	        initWorkdir();
	        panel = new JPanel(new BorderLayout(8, 8));

	        JPanel top = new JPanel(new FlowLayout(FlowLayout.LEFT, 8, 8));
	        btnEmit    = new JButton("Emit");
	        btnReplace = new JButton("Replace");
	        btnImport  = new JButton("Import");
	        btnShell   = new JButton("Shell");
	        top.add(btnEmit);
	        top.add(btnReplace);
	        top.add(btnImport);
	        top.add(btnShell);

	        editor = new JTextArea(18, 80);
	        editor.setFont(new java.awt.Font("Monospaced", java.awt.Font.PLAIN, 12));
	        editorScroll = new JScrollPane(editor,
	            JScrollPane.VERTICAL_SCROLLBAR_AS_NEEDED,
	            JScrollPane.HORIZONTAL_SCROLLBAR_AS_NEEDED);

	        status = new JLabel("Ready.");

	        panel.add(top, BorderLayout.NORTH);
	        panel.add(editorScroll, BorderLayout.CENTER);
	        panel.add(status, BorderLayout.SOUTH);
	        buildConsolePanel();
	        	
	        btnEmit.addActionListener(e -> {
	            emitHandler();
	            System.out.println("[KatanaPlugin] Emit clicked");
	        });
	        btnReplace.addActionListener(e -> {
	            replaceHandler();
	            System.out.println("[KatanaPlugin] Replace clicked");
	        });
	        btnImport.addActionListener(e -> {
	            importHandler();
	            System.out.println("[KatanaPlugin] Import clicked");
	        });
	        btnShell.addActionListener(e -> {
	            if (!shellOpen) openShell();
	            else closeShell();
	            System.out.println("[KatanaPlugin] Shell clicked");
	        });
	        setVisible(true);
	        setDefaultWindowPosition(WindowPosition.LEFT);
	    }

	    @Override
	    public JComponent getComponent() {
	        return panel;
	    }
	}
}
