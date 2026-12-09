/*------------------------------------------------------------------------------
	Filename: example5.cpp
	
	Description: Demonstrate the basic drawing functions available in libgerbv
		by drawing a smiley face and exporting the layer to a new RS274X file.

	Instructions: Make sure you are in the example-code directory, and compile
		this program with the following command:

	c++ -Wall -g `pkg-config --cflags libgerbv` `pkg-config --libs libgerbv` example5.cpp -o example5

	Run with the following command:
	
	./example5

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

int
main() {
	/* create a new, blank, image */
	std::unique_ptr<gerbv_image_t> workingImage = gerbv_create_image(nullptr);
	
	/* draw the nose */
	workingImage->create_line_object(1.5, 1.5, 1.6, 1.3, 0.020, GERBV_APTYPE_CIRCLE);
	workingImage->create_line_object(1.5, 1.5, 1.4, 1.3, 0.020, GERBV_APTYPE_CIRCLE);
	workingImage->create_line_object(1.4, 1.3, 1.6, 1.3, 0.020, GERBV_APTYPE_CIRCLE);
	
	/* draw the eyes */
	workingImage->create_arc_object(1, 2, 0.1, 0, 360, 0.020, GERBV_APTYPE_CIRCLE);
	workingImage->create_arc_object(2, 2, 0.1, 0, 360, 0.020, GERBV_APTYPE_CIRCLE);
	
	/* draw the mouth */
	workingImage->create_arc_object(1.5, 1.5, 0.75, -30, -150, 0.20, GERBV_APTYPE_CIRCLE);
	
	/* draw the head */
	workingImage->create_arc_object(1.5, 1.5, 1.5, 0, 360, 0.02, GERBV_APTYPE_CIRCLE);
	
	/* draw the ears */
	workingImage->create_rectangle_object(-0.2, 1.3, 0.2, 0.4);
	workingImage->create_rectangle_object(3, 1.3, 0.2, 0.4);

	/* export the drawn image to a new rs274x file */
	const gerbv_user_transformation_t identityTransform = {0, 0, 1, 1, 0, false, false, false};
	gerbv_export_rs274x_file_from_image("example5-output.gbx", *workingImage, identityTransform);

	return 0;
}