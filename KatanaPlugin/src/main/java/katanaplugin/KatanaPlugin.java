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

import ghidra.MiscellaneousPluginPackage;
import ghidra.app.plugin.PluginCategoryNames;
import ghidra.app.plugin.ProgramPlugin;
import ghidra.framework.options.ToolOptions;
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
	private static final String HELP_TOPIC = KatanaPlugin.class.getPackage().getName();

	private KatanaProvider provider;

	/**
	 * Plugin constructor.
	 *
	 * @param tool The plugin tool that this plugin is added to.
	 */
	public KatanaPlugin(PluginTool tool) {
		super(tool);
		provider = new KatanaProvider(this, getName());
		provider.setHelpLocation(new HelpLocation(HELP_TOPIC, "Katana_Plugin"));
	}

	@Override
	public void init() {
		super.init();
		ToolOptions options = tool.getOptions(OPTIONS_CATEGORY);
		HelpLocation help = new HelpLocation(HELP_TOPIC, "Options");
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
}
