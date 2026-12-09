/*------------------------------------------------------------------------------
	Filename: example1.cpp
	
	Description: Loads example1-input.gbx into a project, and then exports
		the layer back to another RS274X file.

	Instructions: Make sure you are in the example-code directory, and compile
		this program with the following command:

	c++ -Wall -g `pkg-config --cflags libgerbv` `pkg-config --libs libgerbv` example1.cpp -o example1

	Run with the following command:
	
	./example1

	Common compiling problems:
		1. If you are compiling gerbv from source, make sure you run
			"make install" before trying to compile this example. This
			ensures libgerbv is correctly installed and can be found.
		2. If you installed gerbv to "/usr/local" (the default), many
			distributions don't correctly point pkgconfig to this target.
			To fix this, add the following to your ~/.bashrc file:
			
			export PKG_CONFIG_PATH=/usr/local/lib/pkgconfig/:/usr/lib/pkgconfig/ 

	Note: libgerbv is a C++-only library (C++23); its public header uses
		std::string, std::unique_ptr and other C++ constructs, so this
		example has to be compiled with a C++ compiler.
------------------------------------------------------------------------------*/

#include "gerbv.h"

#include <print>

int
main() {
	/* create a top level libgerbv structure */
	gerbv_project_t *mainProject = gerbv_create_project();

	/* parse a Gerber file and store it in the gerbv_project_t struct */
	mainProject->open_layer_from_filename("example1-input.gbx");
	
	/* make sure we parsed the file */
	if (mainProject->file.empty() || mainProject->file[0] == nullptr) {
		std::println(stderr, "There was an error parsing the file.");
		gerbv_destroy_project(mainProject);
		return 1;
	}
		
	/* export the first (and only) image in the project, which will be the
	   one we just loaded */
	gerbv_export_rs274x_file_from_image("example1-output.gbx",
			mainProject->file[0]->image.get(), nullptr);

	/* destroy the top-level structure and free all memory */
	gerbv_destroy_project(mainProject);
	return 0;
}