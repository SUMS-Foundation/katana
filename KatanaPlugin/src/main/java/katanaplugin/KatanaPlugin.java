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
import java.io.Console;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.OutputStreamWriter;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;

import javax.swing.*;

import docking.ActionContext;
import docking.ComponentProvider;
import docking.WindowPosition;
import docking.action.DockingAction;
import docking.action.ToolBarData;
import ghidra.app.ExamplesPluginPackage;
import ghidra.app.plugin.PluginCategoryNames;
import ghidra.app.plugin.ProgramPlugin;
import ghidra.app.util.importer.MessageLog;
import ghidra.framework.plugintool.*;
import ghidra.framework.plugintool.util.PluginStatus;
import ghidra.program.model.listing.Program;
import ghidra.util.HelpLocation;
import ghidra.util.Msg;
import resources.Icons;

/**
 * Provide class-level documentation that describes what this plugin does.
 */
//@formatter:off
@PluginInfo(
	status = PluginStatus.STABLE,
	packageName = ExamplesPluginPackage.NAME,
	category = PluginCategoryNames.EXAMPLES,
	shortDescription = "Katana Plugin.",
	description = "Katana Plugin: Enable .eh_frame(decompilation/edit/replace and katana shell."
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

		// Customize provider (or remove if a provider is not desired)
		String pluginName = getName();
		provider = new KatanaProvider(this, pluginName);

		// Customize help (or remove if help is not desired)
		String topicName = this.getClass().getPackage().getName();
		String anchorName = "HelpAnchor";
		provider.setHelpLocation(new HelpLocation(topicName, anchorName));
	}

	@Override
	public void init() {
		super.init();
		System.out.println("[katana plugin] init()");
		System.out.println(getCurrentProgram());
		provider.setProgram(getCurrentProgram());
	}
    
	@Override
    protected void programActivated(Program program) {
		System.out.println("[katana plugin] progActivated");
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
	            status.setText("Nenhum programa ativo.");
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
	            status.setText("prepareSourceElf falhou: " + ex.getMessage());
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
	        if (workDir == null) throw new IOException("workDir não inicializado");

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
	                status.setText("Sem ELF ativo para replace.");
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
	            status.setText("Replace falhou: " + e.getMessage());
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
	    
	    private void shellHandler() {}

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
	            // pede saída limpa
	            writeToShell("quit\n");
	        } catch (Exception ignored) {}

	        try { if (shellStdin != null) shellStdin.close(); } catch (Exception ignored) {}
	        try { if (shellProc != null) shellProc.destroy(); } catch (Exception ignored) {}
	        try { if (shellPump != null) shellPump.interrupt(); } catch (Exception ignored) {}

	        shellProc = null;
	        shellStdin = null;
	        shellPump = null;
	        shellOpen = false;

	        // volta console -> editor
	        panel.remove(consolePanel);
	        panel.add(editorScroll, BorderLayout.CENTER);
	        panel.revalidate(); panel.repaint();
	        btnShell.setText("Shell");
	        status.setText("Shell fechada.");
	    }

	    
	    private void openShell() {
	        try {
	            if (!prepareSourceElf()) {
	                status.setText("Sem ELF ativo para shell.");
	                return;
	            }
	            // troca editor -> console
	            panel.remove(editorScroll);
	            panel.add(consolePanel, BorderLayout.CENTER);
	            panel.revalidate(); panel.repaint();
	            btnShell.setText("Close Shell");
	            shellOpen = true;
	            status.setText("Running katana shell");

	            // inicia o processo
	            ProcessBuilder pb = new ProcessBuilder(KATANA_BIN);
	            pb.directory(workDir.toFile());
	            pb.redirectErrorStream(true);
	            shellProc = pb.start();
	            shellStdin = new BufferedWriter(new OutputStreamWriter(shellProc.getOutputStream()));

	            // pump de saída
	            shellPump = new Thread(() -> {
	                try (BufferedReader r = new BufferedReader(new InputStreamReader(shellProc.getInputStream()))) {
	                    String line;
	                    while ((line = r.readLine()) != null) {
	                        appendConsole(line + "\n");
	                    }
	                } catch (IOException ignored) {
	                } finally {
	                    SwingUtilities.invokeLater(() -> {
	                        if (shellOpen) status.setText("Shell finalizada.");
	                    });
	                }
	            }, "katana-shell-pump");
	            shellPump.setDaemon(true);
	            shellPump.start();

	            // pré-carrega o ELF atual
	            writeToShell("$elf = load \"" + srcElf.toString() + "\"\n");
	            appendConsole("[loaded ELF] " + srcElf + "\n");

	        } catch (Exception ex) {
	            status.setText("Falha ao abrir shell: " + ex.getMessage());
	            ex.printStackTrace();
	            // se falhar, garante estado consistente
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
	            System.out.println("[KatanaPlugin] Import clicked");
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
